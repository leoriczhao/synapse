#pragma once

#include "ink/ink.hpp"
#include <memory>
#include <vector>
#include <string>
#include <functional>
#include <cmath>

namespace synapse {

using ink::i32;
using ink::u32;
using ink::f32;
using ink::f64;
using ink::u8;
using ink::Point;
using ink::Rect;
using ink::Color;

// ============================================================================
// Pin (input/output port on a node)
// ============================================================================

enum class PinKind { Input, Output };

enum class PinType {
    Float,
    Int,
    Bool,
    String,
    Color,
    Any,
};

struct PinId {
    i32 nodeIndex = -1;
    i32 pinIndex  = -1;
    bool operator==(const PinId& o) const {
        return nodeIndex == o.nodeIndex && pinIndex == o.pinIndex;
    }
    bool operator!=(const PinId& o) const { return !(*this == o); }
};

struct Pin {
    std::string name;
    PinKind     kind  = PinKind::Input;
    PinType     type  = PinType::Float;
};

// ============================================================================
// Node
// ============================================================================

struct Node {
    std::string      title;
    f32              x = 0, y = 0;       // position in world space
    f32              w = 160, h = 0;     // width fixed, height computed
    Color            color = {60, 60, 60, 230};
    Color            titleColor = {80, 40, 40, 255};
    std::vector<Pin> pins;

    // Computed layout (filled during paint)
    f32 titleBarH = 0;
};

// ============================================================================
// Connection (link between two pins)
// ============================================================================

struct Connection {
    PinId from;  // must be Output
    PinId to;    // must be Input
};

// ============================================================================
// NodeEditor
// ============================================================================

class NodeEditor {
public:
    NodeEditor();
    ~NodeEditor();

    void setGlyphCache(ink::GlyphCache* cache);
    void resize(i32 w, i32 h);

    // Data manipulation
    i32  addNode(const std::string& title, f32 x, f32 y, Color titleColor = {80, 40, 40, 255});
    void addPin(i32 nodeIndex, const std::string& name, PinKind kind, PinType type = PinType::Float);
    bool addConnection(PinId from, PinId to);
    void removeConnection(i32 index);

    // Rendering
    void paint();
    ink::PixelData getPixels() const;

    // Events
    void mouseDown(i32 x, i32 y, i32 button);  // button: 1=left, 2=middle, 3=right
    void mouseMove(i32 x, i32 y);
    void mouseUp(i32 x, i32 y, i32 button);
    void mouseWheel(i32 x, i32 y, i32 delta);
    void keyPress(i32 keycode);

    // Repaint tracking
    bool needsRepaint() const { return needsRepaint_; }
    void clearRepaintFlag() { needsRepaint_ = false; }

    // Access
    const std::vector<Node>& nodes() const { return nodes_; }
    const std::vector<Connection>& connections() const { return connections_; }

private:
    // Data
    std::vector<Node>       nodes_;
    std::vector<Connection> connections_;

    // View transform (pan + zoom)
    f32 viewX_ = 0, viewY_ = 0;   // pan offset (world origin in screen coords)
    f32 zoom_ = 1.0f;

    // Viewport
    i32 w_ = 0, h_ = 0;

    // Interaction state
    enum class DragMode { None, Node, Pan, Connection };
    DragMode dragMode_ = DragMode::None;
    i32  dragNodeIndex_ = -1;
    f32  dragStartX_ = 0, dragStartY_ = 0;
    f32  dragNodeStartX_ = 0, dragNodeStartY_ = 0;
    f32  dragViewStartX_ = 0, dragViewStartY_ = 0;

    // Connection dragging
    PinId  dragPin_ = {};
    Point  dragEnd_ = {};

    // Selection
    i32 selectedNode_ = -1;

    // Rendering
    ink::GlyphCache* glyphCache_ = nullptr;
    std::unique_ptr<ink::Surface> surface_;
    bool needsRepaint_ = true;

    // Layout constants
    static constexpr f32 kPinRadius    = 6.0f;
    static constexpr f32 kPinSpacing   = 22.0f;
    static constexpr f32 kTitleBarH    = 26.0f;
    static constexpr f32 kNodePadding  = 8.0f;
    static constexpr f32 kNodeRounding = 4.0f;
    static constexpr f32 kGridSize     = 32.0f;
    static constexpr f32 kMinZoom      = 0.2f;
    static constexpr f32 kMaxZoom      = 3.0f;

    // Coordinate transforms
    Point screenToWorld(f32 sx, f32 sy) const;
    Point worldToScreen(f32 wx, f32 wy) const;

    // Layout
    void layoutNode(Node& node);
    f32  nodeHeight(const Node& node) const;
    Point pinPosition(i32 nodeIndex, i32 pinIndex) const;

    // Hit testing
    i32  hitTestNode(f32 wx, f32 wy) const;
    PinId hitTestPin(f32 wx, f32 wy) const;

    // Drawing
    void ensureSurface();
    void drawGrid(ink::Canvas* c);
    void drawConnections(ink::Canvas* c);
    void drawDragConnection(ink::Canvas* c);
    void drawNode(ink::Canvas* c, const Node& node, i32 nodeIndex, bool selected);
    void drawPin(ink::Canvas* c, Point pos, PinType type, bool connected, bool isOutput);

    // Bezier curve drawing for connections
    void drawBezier(ink::Canvas* c, Point p0, Point p3, Color color, f32 width);

    // Color helpers
    Color pinColor(PinType type) const;
    Color darken(Color c, f32 factor) const;
    Color lighten(Color c, f32 factor) const;

    // Check if a pin is connected
    bool isPinConnected(PinId pin) const;
};

} // namespace synapse
