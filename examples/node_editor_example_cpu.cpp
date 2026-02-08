#include "synapse/node_editor.hpp"
#include <xcb/xcb.h>
#include <xcb/shm.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <cstdio>
#include <cstdint>
#include <cstring>

using namespace synapse;

// ============================================================================
// SHM-accelerated pixel transfer
// ============================================================================

struct ShmBuffer {
    xcb_connection_t* conn = nullptr;
    xcb_shm_seg_t     seg  = 0;
    int               shmid = -1;
    void*             addr  = nullptr;
    size_t            size  = 0;
    bool              valid = false;

    bool init(xcb_connection_t* c, size_t bytes) {
        conn = c;
        size = bytes;

        // Check SHM extension
        auto* reply = xcb_shm_query_version_reply(c,
            xcb_shm_query_version(c), nullptr);
        if (!reply) return false;
        free(reply);

        shmid = shmget(IPC_PRIVATE, bytes, IPC_CREAT | 0600);
        if (shmid < 0) return false;

        addr = shmat(shmid, nullptr, 0);
        if (addr == (void*)-1) {
            shmctl(shmid, IPC_RMID, nullptr);
            return false;
        }

        seg = xcb_generate_id(c);
        xcb_shm_attach(c, seg, shmid, 0);
        // Mark for removal after detach
        shmctl(shmid, IPC_RMID, nullptr);

        valid = true;
        return true;
    }

    void destroy() {
        if (!valid) return;
        xcb_shm_detach(conn, seg);
        shmdt(addr);
        valid = false;
    }
};

static void blitShm(xcb_connection_t* conn, xcb_window_t win, xcb_gcontext_t gc,
                     ShmBuffer& shm, const ink::PixelData& pixels) {
    if (!pixels.isValid() || !shm.valid) return;
    size_t needed = pixels.sizeBytes();
    if (needed > shm.size) return;

    memcpy(shm.addr, pixels.data, needed);

    xcb_shm_put_image(conn, win, gc,
                      pixels.width, pixels.height,
                      0, 0, pixels.width, pixels.height,
                      0, 0, 24, XCB_IMAGE_FORMAT_Z_PIXMAP,
                      0, shm.seg, 0);
    xcb_flush(conn);
}

static void blitFallback(xcb_connection_t* conn, xcb_window_t win, xcb_gcontext_t gc,
                          const ink::PixelData& pixels) {
    if (!pixels.isValid()) return;
    xcb_put_image(conn, XCB_IMAGE_FORMAT_Z_PIXMAP, win, gc,
                  pixels.width, pixels.height, 0, 0, 0, 24,
                  pixels.sizeBytes(),
                  static_cast<const uint8_t*>(pixels.data));
    xcb_flush(conn);
}

// ============================================================================
// Demo graph setup
// ============================================================================

static void setupDemoNodes(NodeEditor& editor) {
    // --- Value source nodes ---
    NodeId nFloat1 = editor.addNode("Float", -450, -100, {50, 100, 50, 255});
    PinId  pFloat1Out = editor.addPin(nFloat1, "Value", PinKind::Output, PinType::Float);

    NodeId nFloat2 = editor.addNode("Float", -450, 40, {50, 100, 50, 255});
    PinId  pFloat2Out = editor.addPin(nFloat2, "Value", PinKind::Output, PinType::Float);

    NodeId nTime = editor.addNode("Time", -450, 180, {50, 80, 120, 255});
    PinId  pTimeOut = editor.addPin(nTime, "Elapsed", PinKind::Output, PinType::Float);

    // --- Math nodes ---
    NodeId nAdd = editor.addNode("Add", -200, -80, {120, 50, 50, 255});
    PinId  pAddA   = editor.addPin(nAdd, "A",      PinKind::Input,  PinType::Float);
    PinId  pAddB   = editor.addPin(nAdd, "B",      PinKind::Input,  PinType::Float);
    PinId  pAddOut = editor.addPin(nAdd, "Result", PinKind::Output, PinType::Float);

    NodeId nMul = editor.addNode("Multiply", -200, 100, {120, 50, 50, 255});
    PinId  pMulA   = editor.addPin(nMul, "A",      PinKind::Input,  PinType::Float);
    PinId  pMulB   = editor.addPin(nMul, "B",      PinKind::Input,  PinType::Float);
    PinId  pMulOut = editor.addPin(nMul, "Result", PinKind::Output, PinType::Float);

    // --- Logic node ---
    NodeId nCmp = editor.addNode("Compare", 80, -40, {80, 60, 120, 255});
    PinId  pCmpA    = editor.addPin(nCmp, "A",      PinKind::Input,  PinType::Float);
    PinId  pCmpB    = editor.addPin(nCmp, "B",      PinKind::Input,  PinType::Float);
    PinId  pCmpGt   = editor.addPin(nCmp, "A > B",  PinKind::Output, PinType::Bool);
    PinId  pCmpEq   = editor.addPin(nCmp, "A == B", PinKind::Output, PinType::Bool);

    // --- Output node ---
    NodeId nOut = editor.addNode("Output", 350, -20, {50, 50, 120, 255});
    PinId  pOutVal = editor.addPin(nOut, "Value",   PinKind::Input, PinType::Float);
    PinId  pOutEn  = editor.addPin(nOut, "Enabled", PinKind::Input, PinType::Bool);

    // --- String node ---
    NodeId nFmt = editor.addNode("Format", 80, 140, {100, 60, 100, 255});
    PinId  pFmtIn  = editor.addPin(nFmt, "Input",  PinKind::Input,  PinType::Float);
    PinId  pFmtFmt = editor.addPin(nFmt, "Format", PinKind::Input,  PinType::String);
    PinId  pFmtOut = editor.addPin(nFmt, "Text",   PinKind::Output, PinType::String);

    // --- Color node ---
    NodeId nClr = editor.addNode("Color Mix", 80, 300, {120, 100, 40, 255});
    PinId  pClrA   = editor.addPin(nClr, "Color A", PinKind::Input,  PinType::Color);
    PinId  pClrB   = editor.addPin(nClr, "Color B", PinKind::Input,  PinType::Color);
    PinId  pClrF   = editor.addPin(nClr, "Factor",  PinKind::Input,  PinType::Float);
    PinId  pClrOut = editor.addPin(nClr, "Result",  PinKind::Output, PinType::Color);

    // --- Connections ---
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
// Event processing with motion coalescing
// ============================================================================

// Process a single event, return false if should quit
static bool processEvent(xcb_generic_event_t* ev, NodeEditor& editor,
                          ink::i32& winW, ink::i32& winH) {
    switch (ev->response_type & ~0x80) {
        case XCB_EXPOSE:
            editor.paint();
            break;

        case XCB_CONFIGURE_NOTIFY: {
            auto* cfg = reinterpret_cast<xcb_configure_notify_event_t*>(ev);
            if (cfg->width != winW || cfg->height != winH) {
                winW = cfg->width;
                winH = cfg->height;
                editor.resize(winW, winH);
            }
            break;
        }

        case XCB_BUTTON_PRESS: {
            auto* btn = reinterpret_cast<xcb_button_press_event_t*>(ev);
            if (btn->detail >= 1 && btn->detail <= 3) {
                editor.mouseDown(btn->event_x, btn->event_y, btn->detail);
            } else if (btn->detail == 4) {
                editor.mouseWheel(btn->event_x, btn->event_y, 1);
            } else if (btn->detail == 5) {
                editor.mouseWheel(btn->event_x, btn->event_y, -1);
            }
            break;
        }

        case XCB_BUTTON_RELEASE: {
            auto* btn = reinterpret_cast<xcb_button_release_event_t*>(ev);
            editor.mouseUp(btn->event_x, btn->event_y, btn->detail);
            break;
        }

        case XCB_MOTION_NOTIFY: {
            auto* motion = reinterpret_cast<xcb_motion_notify_event_t*>(ev);
            editor.mouseMove(motion->event_x, motion->event_y);
            break;
        }

        case XCB_KEY_PRESS: {
            auto* key = reinterpret_cast<xcb_key_press_event_t*>(ev);
            if (key->detail == 9) return false;  // Escape
            editor.keyPress(key->detail);
            break;
        }
    }
    return true;
}

int main() {
    // Initialize font
    ink::GlyphCache glyphCache;
    if (!glyphCache.init("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", 13.0f)) {
        if (!glyphCache.init("/usr/share/fonts/TTF/DejaVuSansMono.ttf", 13.0f)) {
            if (!glyphCache.init("/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf", 13.0f)) {
                fprintf(stderr, "Warning: Could not load font, text will not render\n");
            }
        }
    }

    // Create XCB window
    xcb_connection_t* conn = xcb_connect(nullptr, nullptr);
    if (xcb_connection_has_error(conn)) {
        fprintf(stderr, "Cannot open display\n");
        return 1;
    }

    auto setup = xcb_get_setup(conn);
    auto screen = xcb_setup_roots_iterator(setup).data;

    ink::i32 winW = 1200, winH = 800;

    xcb_window_t win = xcb_generate_id(conn);
    uint32_t mask = XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK;
    uint32_t values[] = {
        screen->black_pixel,
        XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_STRUCTURE_NOTIFY |
        XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE |
        XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_KEY_PRESS
    };
    xcb_create_window(conn, XCB_COPY_FROM_PARENT, win, screen->root,
                      0, 0, winW, winH, 0,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
                      mask, values);

    const char* title = "Synapse - Node Editor";
    xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win,
                        XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8,
                        strlen(title), title);

    xcb_map_window(conn, win);
    xcb_flush(conn);

    xcb_gcontext_t gc = xcb_generate_id(conn);
    uint32_t gcMask = XCB_GC_GRAPHICS_EXPOSURES;
    uint32_t gcValues[] = {0};
    xcb_create_gc(conn, gc, win, gcMask, gcValues);

    // Setup SHM for fast pixel transfer
    // Allocate enough for max reasonable window size (4K)
    ShmBuffer shm;
    bool useShm = shm.init(conn, 3840 * 2160 * 4);
    if (useShm) {
        fprintf(stderr, "Using XCB-SHM for pixel transfer\n");
    } else {
        fprintf(stderr, "SHM not available, using xcb_put_image fallback\n");
    }

    // Create node editor
    NodeEditor editor;
    editor.setGlyphCache(&glyphCache);
    editor.resize(winW, winH);
    setupDemoNodes(editor);
    editor.paint();

    printf("Synapse - Node Editor\n");
    printf("=====================\n");
    printf("  Left-click + drag:   Move nodes\n");
    printf("  Left-click on pin:   Create connection (drag to another pin)\n");
    printf("  Middle-click + drag: Pan view\n");
    printf("  Scroll wheel:        Zoom in/out\n");
    printf("  Delete key:          Delete selected node\n");
    printf("  Home key:            Reset view\n");
    printf("  Escape:              Quit\n\n");

    bool running = true;
    while (running) {
        // Block until at least one event arrives
        xcb_generic_event_t* ev = xcb_wait_for_event(conn);
        if (!ev) break;

        running = processEvent(ev, editor, winW, winH);
        free(ev);
        if (!running) break;

        // Drain all pending events (coalesce motion events)
        while ((ev = xcb_poll_for_event(conn)) != nullptr) {
            running = processEvent(ev, editor, winW, winH);
            free(ev);
            if (!running) break;
        }

        // Single repaint + blit after processing all queued events
        if (editor.needsRepaint()) {
            editor.paint();
            editor.clearRepaintFlag();

            ink::PixelData pixels = editor.getPixels();
            if (useShm) {
                blitShm(conn, win, gc, shm, pixels);
            } else {
                blitFallback(conn, win, gc, pixels);
            }
        }
    }

    shm.destroy();
    xcb_free_gc(conn, gc);
    xcb_destroy_window(conn, win);
    xcb_disconnect(conn);
    glyphCache.release();
    return 0;
}
