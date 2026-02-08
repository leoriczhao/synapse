#include "node_editor.hpp"
#include <xcb/xcb.h>
#include <cstdio>
#include <cstdint>
#include <cstring>

using namespace synapse;

static void blitToXcb(xcb_connection_t* conn, xcb_window_t win, xcb_gcontext_t gc,
                       const ink::PixelData& pixels) {
    if (!pixels.isValid()) return;
    xcb_put_image(conn, XCB_IMAGE_FORMAT_Z_PIXMAP, win, gc,
                  pixels.width, pixels.height, 0, 0, 0, 24,
                  pixels.sizeBytes(),
                  static_cast<const uint8_t*>(pixels.data));
    xcb_flush(conn);
}

static void setupDemoNodes(NodeEditor& editor) {
    // ========================================================================
    // Create a blueprint-style node graph demo
    // ========================================================================

    // --- Math nodes ---
    i32 addNode = editor.addNode("Add", -200, -80, {120, 50, 50, 255});
    editor.addPin(addNode, "A",      PinKind::Input,  PinType::Float);
    editor.addPin(addNode, "B",      PinKind::Input,  PinType::Float);
    editor.addPin(addNode, "Result", PinKind::Output, PinType::Float);

    i32 mulNode = editor.addNode("Multiply", -200, 100, {120, 50, 50, 255});
    editor.addPin(mulNode, "A",      PinKind::Input,  PinType::Float);
    editor.addPin(mulNode, "B",      PinKind::Input,  PinType::Float);
    editor.addPin(mulNode, "Result", PinKind::Output, PinType::Float);

    // --- Value source nodes ---
    i32 floatNode1 = editor.addNode("Float", -450, -100, {50, 100, 50, 255});
    editor.addPin(floatNode1, "Value", PinKind::Output, PinType::Float);

    i32 floatNode2 = editor.addNode("Float", -450, 40, {50, 100, 50, 255});
    editor.addPin(floatNode2, "Value", PinKind::Output, PinType::Float);

    i32 floatNode3 = editor.addNode("Time", -450, 180, {50, 80, 120, 255});
    editor.addPin(floatNode3, "Elapsed", PinKind::Output, PinType::Float);

    // --- Logic node ---
    i32 compareNode = editor.addNode("Compare", 80, -40, {80, 60, 120, 255});
    editor.addPin(compareNode, "A",       PinKind::Input,  PinType::Float);
    editor.addPin(compareNode, "B",       PinKind::Input,  PinType::Float);
    editor.addPin(compareNode, "A > B",   PinKind::Output, PinType::Bool);
    editor.addPin(compareNode, "A == B",  PinKind::Output, PinType::Bool);

    // --- Output node ---
    i32 outputNode = editor.addNode("Output", 350, -20, {50, 50, 120, 255});
    editor.addPin(outputNode, "Value",   PinKind::Input, PinType::Float);
    editor.addPin(outputNode, "Enabled", PinKind::Input, PinType::Bool);

    // --- String node ---
    i32 strNode = editor.addNode("Format", 80, 140, {100, 60, 100, 255});
    editor.addPin(strNode, "Input",  PinKind::Input,  PinType::Float);
    editor.addPin(strNode, "Format", PinKind::Input,  PinType::String);
    editor.addPin(strNode, "Text",   PinKind::Output, PinType::String);

    // --- Color node ---
    i32 colorNode = editor.addNode("Color Mix", 80, 300, {120, 100, 40, 255});
    editor.addPin(colorNode, "Color A", PinKind::Input,  PinType::Color);
    editor.addPin(colorNode, "Color B", PinKind::Input,  PinType::Color);
    editor.addPin(colorNode, "Factor",  PinKind::Input,  PinType::Float);
    editor.addPin(colorNode, "Result",  PinKind::Output, PinType::Color);

    // ========================================================================
    // Create connections
    // ========================================================================

    // Float1 -> Add.A
    editor.addConnection({floatNode1, 0}, {addNode, 0});
    // Float2 -> Add.B
    editor.addConnection({floatNode2, 0}, {addNode, 1});
    // Float2 -> Multiply.A
    editor.addConnection({floatNode2, 0}, {mulNode, 0});
    // Time -> Multiply.B
    editor.addConnection({floatNode3, 0}, {mulNode, 1});
    // Add.Result -> Compare.A
    editor.addConnection({addNode, 2}, {compareNode, 0});
    // Multiply.Result -> Compare.B
    editor.addConnection({mulNode, 2}, {compareNode, 1});
    // Add.Result -> Output.Value
    editor.addConnection({addNode, 2}, {outputNode, 0});
    // Compare.A>B -> Output.Enabled
    editor.addConnection({compareNode, 2}, {outputNode, 1});
    // Multiply.Result -> Format.Input
    editor.addConnection({mulNode, 2}, {strNode, 0});
    // Multiply.Result -> ColorMix.Factor
    editor.addConnection({mulNode, 2}, {colorNode, 2});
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

    i32 winW = 1200, winH = 800;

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

    // Set window title
    const char* title = "Synapse - Node Editor Demo";
    xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win,
                        XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8,
                        strlen(title), title);

    xcb_map_window(conn, win);
    xcb_flush(conn);

    // Create GC for blitting
    xcb_gcontext_t gc = xcb_generate_id(conn);
    uint32_t gcMask = XCB_GC_GRAPHICS_EXPOSURES;
    uint32_t gcValues[] = {0};
    xcb_create_gc(conn, gc, win, gcMask, gcValues);

    // Create node editor
    NodeEditor editor;
    editor.setGlyphCache(&glyphCache);
    editor.resize(winW, winH);

    // Setup demo nodes
    setupDemoNodes(editor);

    // Initial paint
    editor.paint();

    // Print instructions
    printf("Synapse - Node Editor Demo\n");
    printf("==========================\n");
    printf("  Left-click + drag:   Move nodes\n");
    printf("  Left-click on pin:   Create connection (drag to another pin)\n");
    printf("  Middle-click + drag: Pan view\n");
    printf("  Scroll wheel:        Zoom in/out\n");
    printf("  Delete key:          Delete selected node\n");
    printf("  Home key:            Reset view\n");
    printf("\n");

    bool running = true;
    while (running) {
        xcb_generic_event_t* ev = xcb_wait_for_event(conn);
        if (!ev) break;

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
                    editor.paint();
                }
                break;
            }

            case XCB_BUTTON_PRESS: {
                auto* btn = reinterpret_cast<xcb_button_press_event_t*>(ev);
                if (btn->detail == 1) {
                    editor.mouseDown(btn->event_x, btn->event_y, 1);
                } else if (btn->detail == 2) {
                    editor.mouseDown(btn->event_x, btn->event_y, 2);
                } else if (btn->detail == 3) {
                    editor.mouseDown(btn->event_x, btn->event_y, 3);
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
                // Escape to quit (keycode 9 on X11)
                if (key->detail == 9) {
                    running = false;
                } else {
                    editor.keyPress(key->detail);
                }
                break;
            }
        }
        free(ev);

        if (editor.needsRepaint()) {
            editor.paint();
            editor.clearRepaintFlag();
        }

        ink::PixelData pixels = editor.getPixels();
        if (pixels.isValid()) {
            blitToXcb(conn, win, gc, pixels);
        }
    }

    xcb_free_gc(conn, gc);
    xcb_destroy_window(conn, win);
    xcb_disconnect(conn);
    glyphCache.release();
    return 0;
}
