// Synapse GL example - renders node editor directly to the window backbuffer
// using ink's GLBackend::MakeDefault (fbo=0).
//
// Window management: GLX (X11 + OpenGL context)
// Rendering: ink GLBackend -> default framebuffer -> glXSwapBuffers

#include "synapse/node_editor.hpp"

#if INK_HAS_GL

#include <ink/gpu/gl_backend.hpp>
#include <GL/glew.h>
#include <GL/glx.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

// X11 headers define Bool as a macro - undefine to avoid conflict with PinType::Bool
#undef Bool
#undef True
#undef False

#include <cstdio>
#include <cstring>

using namespace synapse;

// ============================================================================
// Demo graph (same as CPU example)
// ============================================================================

static void setupDemoNodes(NodeEditor& editor) {
    NodeId nFloat1 = editor.addNode("Float", -450, -100, {50, 100, 50, 255});
    PinId  pFloat1Out = editor.addPin(nFloat1, "Value", PinKind::Output, PinType::Float);

    NodeId nFloat2 = editor.addNode("Float", -450, 40, {50, 100, 50, 255});
    PinId  pFloat2Out = editor.addPin(nFloat2, "Value", PinKind::Output, PinType::Float);

    NodeId nTime = editor.addNode("Time", -450, 180, {50, 80, 120, 255});
    PinId  pTimeOut = editor.addPin(nTime, "Elapsed", PinKind::Output, PinType::Float);

    NodeId nAdd = editor.addNode("Add", -200, -80, {120, 50, 50, 255});
    PinId  pAddA   = editor.addPin(nAdd, "A",      PinKind::Input,  PinType::Float);
    PinId  pAddB   = editor.addPin(nAdd, "B",      PinKind::Input,  PinType::Float);
    PinId  pAddOut = editor.addPin(nAdd, "Result", PinKind::Output, PinType::Float);

    NodeId nMul = editor.addNode("Multiply", -200, 100, {120, 50, 50, 255});
    PinId  pMulA   = editor.addPin(nMul, "A",      PinKind::Input,  PinType::Float);
    PinId  pMulB   = editor.addPin(nMul, "B",      PinKind::Input,  PinType::Float);
    PinId  pMulOut = editor.addPin(nMul, "Result", PinKind::Output, PinType::Float);

    NodeId nCmp = editor.addNode("Compare", 80, -40, {80, 60, 120, 255});
    PinId  pCmpA    = editor.addPin(nCmp, "A",      PinKind::Input,  PinType::Float);
    PinId  pCmpB    = editor.addPin(nCmp, "B",      PinKind::Input,  PinType::Float);
    PinId  pCmpGt   = editor.addPin(nCmp, "A > B",  PinKind::Output, PinType::Bool);
    PinId  pCmpEq   = editor.addPin(nCmp, "A == B", PinKind::Output, PinType::Bool);

    NodeId nOut = editor.addNode("Output", 350, -20, {50, 50, 120, 255});
    PinId  pOutVal = editor.addPin(nOut, "Value",   PinKind::Input, PinType::Float);
    PinId  pOutEn  = editor.addPin(nOut, "Enabled", PinKind::Input, PinType::Bool);

    NodeId nFmt = editor.addNode("Format", 80, 140, {100, 60, 100, 255});
    PinId  pFmtIn  = editor.addPin(nFmt, "Input",  PinKind::Input,  PinType::Float);
    PinId  pFmtFmt = editor.addPin(nFmt, "Format", PinKind::Input,  PinType::String);
    PinId  pFmtOut = editor.addPin(nFmt, "Text",   PinKind::Output, PinType::String);

    NodeId nClr = editor.addNode("Color Mix", 80, 300, {120, 100, 40, 255});
    PinId  pClrA   = editor.addPin(nClr, "Color A", PinKind::Input,  PinType::Color);
    PinId  pClrB   = editor.addPin(nClr, "Color B", PinKind::Input,  PinType::Color);
    PinId  pClrF   = editor.addPin(nClr, "Factor",  PinKind::Input,  PinType::Float);
    PinId  pClrOut = editor.addPin(nClr, "Result",  PinKind::Output, PinType::Color);

    editor.addLink(pFloat1Out, pAddA);
    editor.addLink(pFloat2Out, pAddB);
    editor.addLink(pFloat2Out, pMulA);
    editor.addLink(pTimeOut,   pMulB);
    editor.addLink(pAddOut,    pCmpA);
    editor.addLink(pMulOut,    pCmpB);
    editor.addLink(pAddOut,    pOutVal);
    editor.addLink(pCmpGt,    pOutEn);
    editor.addLink(pMulOut,    pFmtIn);
    editor.addLink(pMulOut,    pClrF);

    (void)pCmpEq; (void)pFmtFmt; (void)pFmtOut;
    (void)pClrA; (void)pClrB; (void)pClrOut;
}

// ============================================================================
// X11 keycode -> button mapping
// ============================================================================

static int xbuttonToSynapse(unsigned int button) {
    switch (button) {
        case Button1: return 1;  // left
        case Button2: return 2;  // middle
        case Button3: return 3;  // right
        default: return 0;
    }
}

int main() {
    // --- Open X display ---
    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) {
        fprintf(stderr, "Cannot open X display\n");
        return 1;
    }

    int screen = DefaultScreen(dpy);

    // --- Choose GLX visual ---
    int glxAttribs[] = {
        GLX_RGBA,
        GLX_DOUBLEBUFFER,
        GLX_RED_SIZE,   8,
        GLX_GREEN_SIZE, 8,
        GLX_BLUE_SIZE,  8,
        GLX_ALPHA_SIZE, 8,
        GLX_DEPTH_SIZE, 0,
        None
    };

    XVisualInfo* vi = glXChooseVisual(dpy, screen, glxAttribs);
    if (!vi) {
        fprintf(stderr, "No suitable GLX visual\n");
        XCloseDisplay(dpy);
        return 1;
    }

    // --- Create window ---
    int winW = 1200, winH = 800;

    Colormap cmap = XCreateColormap(dpy, RootWindow(dpy, screen), vi->visual, AllocNone);
    XSetWindowAttributes swa = {};
    swa.colormap = cmap;
    swa.event_mask = ExposureMask | StructureNotifyMask |
                     ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | KeyPressMask;

    Window win = XCreateWindow(dpy, RootWindow(dpy, screen),
                               0, 0, winW, winH, 0,
                               vi->depth, InputOutput, vi->visual,
                               CWColormap | CWEventMask, &swa);

    XStoreName(dpy, win, "Synapse - Node Editor (GL)");
    XMapWindow(dpy, win);

    // --- Create GL context ---
    GLXContext glCtx = glXCreateContext(dpy, vi, nullptr, GL_TRUE);
    XFree(vi);

    if (!glCtx) {
        fprintf(stderr, "Failed to create GLX context\n");
        XDestroyWindow(dpy, win);
        XCloseDisplay(dpy);
        return 1;
    }

    glXMakeCurrent(dpy, win, glCtx);

    // --- Init GLEW ---
    glewExperimental = GL_TRUE;
    GLenum glewErr = glewInit();
    if (glewErr != GLEW_OK) {
        fprintf(stderr, "GLEW init failed: %s\n", glewGetErrorString(glewErr));
        glXDestroyContext(dpy, glCtx);
        XDestroyWindow(dpy, win);
        XCloseDisplay(dpy);
        return 1;
    }
    // Clear any GL error from glewInit
    while (glGetError() != GL_NO_ERROR) {}

    printf("GL Vendor:   %s\n", glGetString(GL_VENDOR));
    printf("GL Renderer: %s\n", glGetString(GL_RENDERER));
    printf("GL Version:  %s\n", glGetString(GL_VERSION));

    // --- Init font ---
    ink::GlyphCache glyphCache;
    if (!glyphCache.init("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", 13.0f)) {
        if (!glyphCache.init("/usr/share/fonts/TTF/DejaVuSansMono.ttf", 13.0f)) {
            if (!glyphCache.init("/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf", 13.0f)) {
                fprintf(stderr, "Warning: Could not load font\n");
            }
        }
    }

    // --- Create GPU surface rendering to default framebuffer ---
    auto glBackend = ink::GLBackend::MakeDefault(winW, winH);
    auto gpuSurface = ink::Surface::MakeGpu(std::move(glBackend), winW, winH);

    // --- Create node editor ---
    NodeEditor editor;
    editor.setGlyphCache(&glyphCache);
    editor.setSurface(std::move(gpuSurface));
    editor.resize(winW, winH);
    setupDemoNodes(editor);

    printf("\nSynapse - Node Editor (OpenGL)\n");
    printf("==============================\n");
    printf("  Left-click + drag:   Move nodes\n");
    printf("  Left-click on pin:   Create connection\n");
    printf("  Middle-click + drag: Pan view\n");
    printf("  Scroll wheel:        Zoom in/out\n");
    printf("  Delete key:          Delete selected node\n");
    printf("  Home key:            Reset view\n");
    printf("  Escape:              Quit\n\n");

    // WM_DELETE_WINDOW protocol
    Atom wmDelete = XInternAtom(dpy, "WM_DELETE_WINDOW", 0);
    XSetWMProtocols(dpy, win, &wmDelete, 1);

    bool running = true;
    while (running) {
        // Drain all pending events
        while (XPending(dpy) > 0) {
            XEvent ev;
            XNextEvent(dpy, &ev);

            switch (ev.type) {
                case Expose:
                    editor.paint();
                    glXSwapBuffers(dpy, win);
                    break;

                case ConfigureNotify: {
                    int newW = ev.xconfigure.width;
                    int newH = ev.xconfigure.height;
                    if (newW != winW || newH != winH) {
                        winW = newW;
                        winH = newH;
                        glViewport(0, 0, winW, winH);
                        editor.resize(winW, winH);
                    }
                    break;
                }

                case ButtonPress: {
                    int btn = xbuttonToSynapse(ev.xbutton.button);
                    if (btn >= 1 && btn <= 3) {
                        editor.mouseDown(ev.xbutton.x, ev.xbutton.y, btn);
                    } else if (ev.xbutton.button == Button4) {
                        editor.mouseWheel(ev.xbutton.x, ev.xbutton.y, 1);
                    } else if (ev.xbutton.button == Button5) {
                        editor.mouseWheel(ev.xbutton.x, ev.xbutton.y, -1);
                    }
                    break;
                }

                case ButtonRelease: {
                    int btn = xbuttonToSynapse(ev.xbutton.button);
                    editor.mouseUp(ev.xbutton.x, ev.xbutton.y, btn);
                    break;
                }

                case MotionNotify:
                    editor.mouseMove(ev.xmotion.x, ev.xmotion.y);
                    break;

                case KeyPress: {
                    KeySym sym = XLookupKeysym(&ev.xkey, 0);
                    if (sym == XK_Escape) {
                        running = false;
                    } else if (sym == XK_Delete) {
                        editor.keyPress(119);  // X11 keycode for Delete
                    } else if (sym == XK_Home) {
                        editor.keyPress(110);  // X11 keycode for Home
                    }
                    break;
                }

                case ClientMessage:
                    if (static_cast<Atom>(ev.xclient.data.l[0]) == wmDelete) {
                        running = false;
                    }
                    break;
            }
        }

        // Repaint if needed
        if (editor.needsRepaint()) {
            editor.paint();
            editor.clearRepaintFlag();
            glXSwapBuffers(dpy, win);
        } else {
            // No work to do - wait for next event to avoid busy-spinning
            XEvent ev;
            XPeekEvent(dpy, &ev);  // blocks until event available
        }
    }

    // Cleanup
    glyphCache.release();
    glXMakeCurrent(dpy, None, nullptr);
    glXDestroyContext(dpy, glCtx);
    XDestroyWindow(dpy, win);
    XFreeColormap(dpy, cmap);
    XCloseDisplay(dpy);
    return 0;
}

#else // !INK_HAS_GL

#include <cstdio>

int main() {
    fprintf(stderr, "This example requires INK_HAS_GL=1 (OpenGL + GLEW).\n");
    fprintf(stderr, "Rebuild with: cmake -B build -DINK_ENABLE_GL=ON\n");
    return 1;
}

#endif
