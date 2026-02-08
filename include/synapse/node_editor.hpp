#pragma once

// Synapse - A visual node editor built on ink
//
// Architecture:
//   - Stable ID-based data model (no fragile array indices)
//   - Rendering via ink::Surface with Canvas API
//   - Platform-agnostic: accepts events, produces pixels

#include <ink/ink.hpp>
#include <memory>
#include <vector>
#include <string>
#include <unordered_map>
#include <cmath>

namespace synapse {

// ============================================================================
// Stable identifiers
// ============================================================================

using NodeId = ink::u32;
using PinId  = ink::u32;
using LinkId = ink::u32;

static constexpr NodeId kInvalidNode = 0;
static constexpr PinId  kInvalidPin  = 0;
static constexpr LinkId kInvalidLink = 0;

// ============================================================================
// Pin
// ============================================================================

enum class PinKind { Input, Output };

enum class PinType {
    Flow,       // execution flow (white)
    Float,      // green
    Int,        // cyan
    Bool,       // red
    String,     // purple
    Color,      // yellow
    Any,        // gray
};

struct Pin {
    PinId       id    = kInvalidPin;
    NodeId      owner = kInvalidNode;
    std::string name;
    PinKind     kind  = PinKind::Input;
    PinType     type  = PinType::Float;
};

// ============================================================================
// Node
// ============================================================================

struct Node {
    NodeId               id = kInvalidNode;
    std::string          title;
    ink::f32             x = 0, y = 0;          // world-space position
    ink::f32             w = 170, h = 0;         // width fixed, height computed
    ink::Color           color      = {55, 55, 55, 240};
    ink::Color           titleColor = {90, 45, 45, 255};
    std::vector<PinId>   inputs;                 // ordered input pin IDs
    std::vector<PinId>   outputs;                // ordered output pin IDs

    // Computed layout
    ink::f32 titleBarH = 0;
};

// ============================================================================
// Link (connection between an output pin and an input pin)
// ============================================================================

struct Link {
    LinkId id   = kInvalidLink;
    PinId  from = kInvalidPin;   // must be Output
    PinId  to   = kInvalidPin;   // must be Input
};

// ============================================================================
// NodeEditor
// ============================================================================

class NodeEditor {
public:
    NodeEditor();
    ~NodeEditor();

    // --- Setup ---
    void setGlyphCache(ink::GlyphCache* cache);
    void resize(ink::i32 w, ink::i32 h);

    /// Attach an externally-created surface (e.g. GPU surface).
    /// The NodeEditor will use this instead of creating its own raster surface.
    /// Ownership is transferred. Pass nullptr to revert to auto-created raster.
    void setSurface(std::unique_ptr<ink::Surface> surface);

    // --- Data manipulation (returns stable IDs) ---
    NodeId addNode(const std::string& title, ink::f32 x, ink::f32 y,
                   ink::Color titleColor = {90, 45, 45, 255});
    PinId  addPin(NodeId node, const std::string& name,
                  PinKind kind, PinType type = PinType::Float);
    LinkId addLink(PinId from, PinId to);

    void removeNode(NodeId id);
    void removeLink(LinkId id);

    // --- Queries ---
    const Node* findNode(NodeId id) const;
    const Pin*  findPin(PinId id) const;
    const Link* findLink(LinkId id) const;

    // --- Rendering ---
    void paint();
    ink::PixelData getPixels() const;

    // --- Events ---
    void mouseDown(ink::i32 x, ink::i32 y, ink::i32 button);
    void mouseMove(ink::i32 x, ink::i32 y);
    void mouseUp(ink::i32 x, ink::i32 y, ink::i32 button);
    void mouseWheel(ink::i32 x, ink::i32 y, ink::i32 delta);
    void keyPress(ink::i32 keycode);

    // --- Repaint tracking ---
    bool needsRepaint() const { return dirty_; }
    void clearRepaintFlag()   { dirty_ = false; }

    // --- Read-only access ---
    const std::vector<Node>& nodes() const { return drawOrder_; }
    const std::vector<Link>& links() const { return links_; }

private:
    // ID generation
    NodeId nextNodeId_ = 1;
    PinId  nextPinId_  = 1;
    LinkId nextLinkId_ = 1;

    // Data storage (maps for O(1) lookup by ID)
    std::unordered_map<NodeId, Node> nodeMap_;
    std::unordered_map<PinId, Pin>   pinMap_;

    // Draw order (back-to-front); stores copies for rendering
    std::vector<Node> drawOrder_;
    std::vector<Link> links_;

    // Rebuild drawOrder_ from nodeMap_
    std::vector<NodeId> zOrder_;   // node IDs in draw order
    void rebuildDrawOrder();

    // View transform
    ink::f32 viewX_ = 0, viewY_ = 0;
    ink::f32 zoom_ = 1.0f;

    // Viewport
    ink::i32 vpW_ = 0, vpH_ = 0;

    // Interaction state machine
    enum class Drag { None, Node, Pan, Link };
    Drag     drag_         = Drag::None;
    NodeId   dragNodeId_   = kInvalidNode;
    ink::f32 dragStartX_   = 0, dragStartY_   = 0;
    ink::f32 dragNodeOrigX_= 0, dragNodeOrigY_= 0;
    ink::f32 dragViewOrigX_= 0, dragViewOrigY_= 0;

    // Link dragging
    PinId      dragPin_  = kInvalidPin;
    ink::Point dragEnd_  = {};

    // Selection
    NodeId selectedNode_ = kInvalidNode;

    // Rendering
    ink::GlyphCache*                glyphCache_ = nullptr;
    std::unique_ptr<ink::Surface>   surface_;
    bool externalSurface_ = false;   // true if surface was set via setSurface()
    bool dirty_ = true;

    // Layout constants
    static constexpr ink::f32 kPinRadius   = 5.5f;
    static constexpr ink::f32 kPinSpacing  = 24.0f;
    static constexpr ink::f32 kTitleBarH   = 28.0f;
    static constexpr ink::f32 kNodePadding = 10.0f;
    static constexpr ink::f32 kGridSize    = 32.0f;
    static constexpr ink::f32 kMinZoom     = 0.15f;
    static constexpr ink::f32 kMaxZoom     = 4.0f;

    // Coordinate transforms
    ink::Point screenToWorld(ink::f32 sx, ink::f32 sy) const;
    ink::Point worldToScreen(ink::f32 wx, ink::f32 wy) const;

    // Layout
    void layoutNode(Node& node);
    ink::Point pinWorldPos(PinId pinId) const;

    // Hit testing
    NodeId hitTestNode(ink::f32 wx, ink::f32 wy) const;
    PinId  hitTestPin(ink::f32 wx, ink::f32 wy) const;

    // Drawing
    void ensureSurface();
    void drawGrid(ink::Canvas* c);
    void drawLinks(ink::Canvas* c);
    void drawDragLink(ink::Canvas* c);
    void drawNode(ink::Canvas* c, const Node& node, bool selected);
    void drawPin(ink::Canvas* c, ink::Point pos, PinType type, bool connected);
    void drawBezier(ink::Canvas* c, ink::Point p0, ink::Point p3,
                    ink::Color color, ink::f32 width);

    // Helpers
    ink::Color pinColor(PinType type) const;
    ink::Color darken(ink::Color c, ink::f32 factor) const;
    ink::Color lighten(ink::Color c, ink::f32 factor) const;
    bool isPinConnected(PinId pin) const;
    void bringToFront(NodeId id);
    void markDirty() { dirty_ = true; }
};

} // namespace synapse
