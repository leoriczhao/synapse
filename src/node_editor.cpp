#include "node_editor.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace synapse {

// ============================================================================
// Construction / Setup
// ============================================================================

NodeEditor::NodeEditor() {
    // Default view: center the origin
    viewX_ = 400;
    viewY_ = 300;
}

NodeEditor::~NodeEditor() = default;

void NodeEditor::setGlyphCache(ink::GlyphCache* cache) {
    glyphCache_ = cache;
    needsRepaint_ = true;
}

void NodeEditor::resize(i32 w, i32 h) {
    if (w_ == w && h_ == h) return;
    w_ = w;
    h_ = h;
    if (surface_) {
        surface_->resize(w, h);
    }
    needsRepaint_ = true;
}

// ============================================================================
// Data Manipulation
// ============================================================================

i32 NodeEditor::addNode(const std::string& title, f32 x, f32 y, Color titleColor) {
    Node node;
    node.title = title;
    node.x = x;
    node.y = y;
    node.titleColor = titleColor;
    nodes_.push_back(std::move(node));
    i32 idx = static_cast<i32>(nodes_.size()) - 1;
    layoutNode(nodes_[idx]);
    needsRepaint_ = true;
    return idx;
}

void NodeEditor::addPin(i32 nodeIndex, const std::string& name, PinKind kind, PinType type) {
    if (nodeIndex < 0 || nodeIndex >= static_cast<i32>(nodes_.size())) return;
    Pin pin;
    pin.name = name;
    pin.kind = kind;
    pin.type = type;
    nodes_[nodeIndex].pins.push_back(std::move(pin));
    layoutNode(nodes_[nodeIndex]);
    needsRepaint_ = true;
}

bool NodeEditor::addConnection(PinId from, PinId to) {
    // Validate
    if (from.nodeIndex < 0 || from.nodeIndex >= static_cast<i32>(nodes_.size())) return false;
    if (to.nodeIndex < 0 || to.nodeIndex >= static_cast<i32>(nodes_.size())) return false;
    auto& fromNode = nodes_[from.nodeIndex];
    auto& toNode   = nodes_[to.nodeIndex];
    if (from.pinIndex < 0 || from.pinIndex >= static_cast<i32>(fromNode.pins.size())) return false;
    if (to.pinIndex < 0 || to.pinIndex >= static_cast<i32>(toNode.pins.size())) return false;
    if (fromNode.pins[from.pinIndex].kind != PinKind::Output) return false;
    if (toNode.pins[to.pinIndex].kind != PinKind::Input) return false;
    if (from.nodeIndex == to.nodeIndex) return false;

    // Check if input already connected (only one connection per input)
    for (auto& conn : connections_) {
        if (conn.to == to) return false;
    }

    Connection conn;
    conn.from = from;
    conn.to = to;
    connections_.push_back(conn);
    needsRepaint_ = true;
    return true;
}

void NodeEditor::removeConnection(i32 index) {
    if (index < 0 || index >= static_cast<i32>(connections_.size())) return;
    connections_.erase(connections_.begin() + index);
    needsRepaint_ = true;
}

// ============================================================================
// Coordinate Transforms
// ============================================================================

Point NodeEditor::screenToWorld(f32 sx, f32 sy) const {
    return { (sx - viewX_) / zoom_, (sy - viewY_) / zoom_ };
}

Point NodeEditor::worldToScreen(f32 wx, f32 wy) const {
    return { wx * zoom_ + viewX_, wy * zoom_ + viewY_ };
}

// ============================================================================
// Layout
// ============================================================================

void NodeEditor::layoutNode(Node& node) {
    // Count inputs and outputs
    i32 inputCount = 0, outputCount = 0;
    for (auto& pin : node.pins) {
        if (pin.kind == PinKind::Input) inputCount++;
        else outputCount++;
    }
    i32 maxPins = std::max(inputCount, outputCount);
    node.titleBarH = kTitleBarH;
    node.h = kTitleBarH + kNodePadding + maxPins * kPinSpacing + kNodePadding;
    if (maxPins == 0) node.h = kTitleBarH + kNodePadding * 2;
}

f32 NodeEditor::nodeHeight(const Node& node) const {
    return node.h;
}

Point NodeEditor::pinPosition(i32 nodeIndex, i32 pinIndex) const {
    if (nodeIndex < 0 || nodeIndex >= static_cast<i32>(nodes_.size())) return {0, 0};
    auto& node = nodes_[nodeIndex];
    if (pinIndex < 0 || pinIndex >= static_cast<i32>(node.pins.size())) return {0, 0};

    auto& pin = node.pins[pinIndex];

    // Count how many pins of the same kind come before this one
    i32 sameKindIndex = 0;
    for (i32 i = 0; i < pinIndex; i++) {
        if (node.pins[i].kind == pin.kind) sameKindIndex++;
    }

    f32 y = node.y + kTitleBarH + kNodePadding + sameKindIndex * kPinSpacing + kPinSpacing * 0.5f;

    if (pin.kind == PinKind::Input) {
        return { node.x, y };
    } else {
        return { node.x + node.w, y };
    }
}

// ============================================================================
// Hit Testing
// ============================================================================

i32 NodeEditor::hitTestNode(f32 wx, f32 wy) const {
    // Test in reverse order (top-most node first)
    for (i32 i = static_cast<i32>(nodes_.size()) - 1; i >= 0; i--) {
        auto& node = nodes_[i];
        if (wx >= node.x && wx <= node.x + node.w &&
            wy >= node.y && wy <= node.y + node.h) {
            return i;
        }
    }
    return -1;
}

PinId NodeEditor::hitTestPin(f32 wx, f32 wy) const {
    f32 hitRadius = kPinRadius * 2.0f;
    for (i32 ni = static_cast<i32>(nodes_.size()) - 1; ni >= 0; ni--) {
        auto& node = nodes_[ni];
        for (i32 pi = 0; pi < static_cast<i32>(node.pins.size()); pi++) {
            Point pos = pinPosition(ni, pi);
            f32 dx = wx - pos.x;
            f32 dy = wy - pos.y;
            if (dx * dx + dy * dy <= hitRadius * hitRadius) {
                return { ni, pi };
            }
        }
    }
    return { -1, -1 };
}

// ============================================================================
// Events
// ============================================================================

void NodeEditor::mouseDown(i32 x, i32 y, i32 button) {
    Point world = screenToWorld(static_cast<f32>(x), static_cast<f32>(y));

    if (button == 1) {
        // Left click: check pin first, then node, then background
        PinId pin = hitTestPin(world.x, world.y);
        if (pin.nodeIndex >= 0) {
            // Start connection drag
            dragMode_ = DragMode::Connection;
            dragPin_ = pin;
            dragEnd_ = world;
            needsRepaint_ = true;
            return;
        }

        i32 nodeIdx = hitTestNode(world.x, world.y);
        if (nodeIdx >= 0) {
            // Start node drag
            dragMode_ = DragMode::Node;
            dragNodeIndex_ = nodeIdx;
            dragStartX_ = world.x;
            dragStartY_ = world.y;
            dragNodeStartX_ = nodes_[nodeIdx].x;
            dragNodeStartY_ = nodes_[nodeIdx].y;
            selectedNode_ = nodeIdx;

            // Move to front (last in array = drawn last = on top)
            if (nodeIdx < static_cast<i32>(nodes_.size()) - 1) {
                Node moved = std::move(nodes_[nodeIdx]);
                nodes_.erase(nodes_.begin() + nodeIdx);
                nodes_.push_back(std::move(moved));
                dragNodeIndex_ = static_cast<i32>(nodes_.size()) - 1;
                selectedNode_ = dragNodeIndex_;

                // Update connection indices
                for (auto& conn : connections_) {
                    if (conn.from.nodeIndex == nodeIdx) conn.from.nodeIndex = dragNodeIndex_;
                    else if (conn.from.nodeIndex > nodeIdx) conn.from.nodeIndex--;
                    if (conn.to.nodeIndex == nodeIdx) conn.to.nodeIndex = dragNodeIndex_;
                    else if (conn.to.nodeIndex > nodeIdx) conn.to.nodeIndex--;
                }
            }

            needsRepaint_ = true;
            return;
        }

        // Background click: deselect
        selectedNode_ = -1;
        needsRepaint_ = true;
    }

    if (button == 2) {
        // Middle click: start pan
        dragMode_ = DragMode::Pan;
        dragStartX_ = static_cast<f32>(x);
        dragStartY_ = static_cast<f32>(y);
        dragViewStartX_ = viewX_;
        dragViewStartY_ = viewY_;
    }
}

void NodeEditor::mouseMove(i32 x, i32 y) {
    Point world = screenToWorld(static_cast<f32>(x), static_cast<f32>(y));

    switch (dragMode_) {
        case DragMode::Node: {
            f32 dx = world.x - dragStartX_;
            f32 dy = world.y - dragStartY_;
            nodes_[dragNodeIndex_].x = dragNodeStartX_ + dx;
            nodes_[dragNodeIndex_].y = dragNodeStartY_ + dy;
            needsRepaint_ = true;
            break;
        }
        case DragMode::Pan: {
            viewX_ = dragViewStartX_ + (static_cast<f32>(x) - dragStartX_);
            viewY_ = dragViewStartY_ + (static_cast<f32>(y) - dragStartY_);
            needsRepaint_ = true;
            break;
        }
        case DragMode::Connection: {
            dragEnd_ = world;
            needsRepaint_ = true;
            break;
        }
        default:
            break;
    }
}

void NodeEditor::mouseUp(i32 x, i32 y, i32 button) {
    if (dragMode_ == DragMode::Connection && button == 1) {
        Point world = screenToWorld(static_cast<f32>(x), static_cast<f32>(y));
        PinId target = hitTestPin(world.x, world.y);

        if (target.nodeIndex >= 0 && target != dragPin_) {
            auto& srcPin = nodes_[dragPin_.nodeIndex].pins[dragPin_.pinIndex];
            auto& dstPin = nodes_[target.nodeIndex].pins[target.pinIndex];

            // Ensure one is output and one is input
            if (srcPin.kind == PinKind::Output && dstPin.kind == PinKind::Input) {
                addConnection(dragPin_, target);
            } else if (srcPin.kind == PinKind::Input && dstPin.kind == PinKind::Output) {
                addConnection(target, dragPin_);
            }
        }
        needsRepaint_ = true;
    }

    dragMode_ = DragMode::None;
    dragNodeIndex_ = -1;
    dragPin_ = { -1, -1 };
}

void NodeEditor::mouseWheel(i32 x, i32 y, i32 delta) {
    f32 factor = (delta > 0) ? 1.1f : 1.0f / 1.1f;
    f32 newZoom = zoom_ * factor;
    newZoom = std::max(kMinZoom, std::min(kMaxZoom, newZoom));

    // Zoom centered on mouse position
    f32 mx = static_cast<f32>(x);
    f32 my = static_cast<f32>(y);
    viewX_ = mx - (mx - viewX_) * (newZoom / zoom_);
    viewY_ = my - (my - viewY_) * (newZoom / zoom_);
    zoom_ = newZoom;

    needsRepaint_ = true;
}

void NodeEditor::keyPress(i32 keycode) {
    // Delete selected node (Delete key = keycode 119 on X11)
    if (keycode == 119 && selectedNode_ >= 0) {
        // Remove connections to/from this node
        connections_.erase(
            std::remove_if(connections_.begin(), connections_.end(),
                [this](const Connection& c) {
                    return c.from.nodeIndex == selectedNode_ || c.to.nodeIndex == selectedNode_;
                }),
            connections_.end());

        nodes_.erase(nodes_.begin() + selectedNode_);

        // Update connection indices
        for (auto& conn : connections_) {
            if (conn.from.nodeIndex > selectedNode_) conn.from.nodeIndex--;
            if (conn.to.nodeIndex > selectedNode_) conn.to.nodeIndex--;
        }

        selectedNode_ = -1;
        needsRepaint_ = true;
    }

    // Reset view (Home key = keycode 110 on X11)
    if (keycode == 110) {
        viewX_ = static_cast<f32>(w_) / 2.0f;
        viewY_ = static_cast<f32>(h_) / 2.0f;
        zoom_ = 1.0f;
        needsRepaint_ = true;
    }
}

// ============================================================================
// Rendering
// ============================================================================

void NodeEditor::ensureSurface() {
    if (!surface_ || w_ <= 0 || h_ <= 0) {
        surface_ = ink::Surface::MakeRaster(w_, h_);
        if (surface_ && glyphCache_) {
            surface_->setGlyphCache(glyphCache_);
        }
    }
}

void NodeEditor::paint() {
    if (w_ <= 0 || h_ <= 0) return;
    ensureSurface();
    if (!surface_) return;

    auto* c = surface_->canvas();
    surface_->beginFrame();

    // Background
    c->fillRect({0, 0, static_cast<f32>(w_), static_cast<f32>(h_)}, {30, 30, 30, 255});

    // Grid
    drawGrid(c);

    // Connections
    drawConnections(c);

    // Drag connection preview
    if (dragMode_ == DragMode::Connection) {
        drawDragConnection(c);
    }

    // Nodes
    for (i32 i = 0; i < static_cast<i32>(nodes_.size()); i++) {
        drawNode(c, nodes_[i], i, i == selectedNode_);
    }

    surface_->endFrame();
    surface_->flush();
    needsRepaint_ = false;
}

ink::PixelData NodeEditor::getPixels() const {
    if (!surface_) return {};
    return surface_->getPixelData();
}

// ============================================================================
// Drawing: Grid
// ============================================================================

void NodeEditor::drawGrid(ink::Canvas* c) {
    Color gridColor = {45, 45, 45, 255};
    Color gridColorMajor = {55, 55, 55, 255};

    f32 gridSize = kGridSize * zoom_;
    f32 majorEvery = 5.0f;

    // Compute visible range
    f32 startX = std::fmod(viewX_, gridSize);
    f32 startY = std::fmod(viewY_, gridSize);
    if (startX < 0) startX += gridSize;
    if (startY < 0) startY += gridSize;

    // Compute world-space grid origin for major line calculation
    f32 worldOriginX = -viewX_ / zoom_;
    f32 worldOriginY = -viewY_ / zoom_;

    // Vertical lines
    for (f32 x = startX; x < static_cast<f32>(w_); x += gridSize) {
        f32 worldX = (x - viewX_) / zoom_;
        f32 gridIndex = worldX / kGridSize;
        bool major = std::fabs(gridIndex - std::round(gridIndex)) < 0.01f &&
                     std::fabs(std::fmod(std::round(gridIndex), majorEvery)) < 0.01f;
        c->drawLine({x, 0}, {x, static_cast<f32>(h_)}, major ? gridColorMajor : gridColor, 1.0f);
    }

    // Horizontal lines
    for (f32 y = startY; y < static_cast<f32>(h_); y += gridSize) {
        f32 worldY = (y - viewY_) / zoom_;
        f32 gridIndex = worldY / kGridSize;
        bool major = std::fabs(gridIndex - std::round(gridIndex)) < 0.01f &&
                     std::fabs(std::fmod(std::round(gridIndex), majorEvery)) < 0.01f;
        c->drawLine({0, y}, {static_cast<f32>(w_), y}, major ? gridColorMajor : gridColor, 1.0f);
    }
}

// ============================================================================
// Drawing: Connections
// ============================================================================

void NodeEditor::drawConnections(ink::Canvas* c) {
    for (auto& conn : connections_) {
        Point fromPos = pinPosition(conn.from.nodeIndex, conn.from.pinIndex);
        Point toPos   = pinPosition(conn.to.nodeIndex, conn.to.pinIndex);

        Point fromScreen = worldToScreen(fromPos.x, fromPos.y);
        Point toScreen   = worldToScreen(toPos.x, toPos.y);

        auto& fromPin = nodes_[conn.from.nodeIndex].pins[conn.from.pinIndex];
        Color color = pinColor(fromPin.type);

        drawBezier(c, fromScreen, toScreen, color, 2.5f * zoom_);
    }
}

void NodeEditor::drawDragConnection(ink::Canvas* c) {
    if (dragPin_.nodeIndex < 0) return;

    Point pinPos = pinPosition(dragPin_.nodeIndex, dragPin_.pinIndex);
    Point fromScreen = worldToScreen(pinPos.x, pinPos.y);
    Point toScreen   = worldToScreen(dragEnd_.x, dragEnd_.y);

    auto& pin = nodes_[dragPin_.nodeIndex].pins[dragPin_.pinIndex];
    Color color = pinColor(pin.type);
    color.a = 180;

    // If dragging from input, swap direction
    if (pin.kind == PinKind::Input) {
        std::swap(fromScreen, toScreen);
    }

    drawBezier(c, fromScreen, toScreen, color, 2.0f * zoom_);
}

void NodeEditor::drawBezier(ink::Canvas* c, Point p0, Point p3, Color color, f32 width) {
    // Cubic bezier with horizontal tangents (like Unreal blueprints)
    f32 dx = std::fabs(p3.x - p0.x);
    f32 tangentLen = std::max(50.0f * zoom_, dx * 0.5f);

    Point p1 = { p0.x + tangentLen, p0.y };
    Point p2 = { p3.x - tangentLen, p3.y };

    // Tessellate bezier into polyline
    constexpr i32 segments = 32;
    Point pts[segments + 1];
    for (i32 i = 0; i <= segments; i++) {
        f32 t = static_cast<f32>(i) / static_cast<f32>(segments);
        f32 u = 1.0f - t;
        f32 tt = t * t;
        f32 uu = u * u;
        f32 uuu = uu * u;
        f32 ttt = tt * t;

        pts[i].x = uuu * p0.x + 3.0f * uu * t * p1.x + 3.0f * u * tt * p2.x + ttt * p3.x;
        pts[i].y = uuu * p0.y + 3.0f * uu * t * p1.y + 3.0f * u * tt * p2.y + ttt * p3.y;
    }

    c->drawPolyline(pts, segments + 1, color, width);
}

// ============================================================================
// Drawing: Nodes
// ============================================================================

void NodeEditor::drawNode(ink::Canvas* c, const Node& node, i32 nodeIndex, bool selected) {
    Point topLeft = worldToScreen(node.x, node.y);
    f32 w = node.w * zoom_;
    f32 h = node.h * zoom_;
    f32 titleH = kTitleBarH * zoom_;

    // Selection highlight (glow effect)
    if (selected) {
        Color glowColor = {255, 176, 50, 80};
        f32 glowSize = 3.0f * zoom_;
        c->fillRect({topLeft.x - glowSize, topLeft.y - glowSize,
                     w + glowSize * 2, h + glowSize * 2}, glowColor);
    }

    // Node body
    c->fillRect({topLeft.x, topLeft.y, w, h}, node.color);

    // Title bar
    c->fillRect({topLeft.x, topLeft.y, w, titleH}, node.titleColor);

    // Title text
    if (glyphCache_) {
        f32 textX = topLeft.x + 8.0f * zoom_;
        f32 textY = topLeft.y + 4.0f * zoom_;
        c->drawText({textX, textY}, node.title, {230, 230, 230, 255});
    }

    // Border
    Color borderColor = selected ? Color{255, 176, 50, 255} : Color{80, 80, 80, 255};
    c->strokeRect({topLeft.x, topLeft.y, w, h}, borderColor, 1.5f);

    // Title bar separator
    c->drawLine({topLeft.x, topLeft.y + titleH},
                {topLeft.x + w, topLeft.y + titleH},
                {80, 80, 80, 255}, 1.0f);

    // Pins
    for (i32 pi = 0; pi < static_cast<i32>(node.pins.size()); pi++) {
        auto& pin = node.pins[pi];
        Point worldPos = pinPosition(nodeIndex, pi);
        Point screenPos = worldToScreen(worldPos.x, worldPos.y);

        PinId pinId = { nodeIndex, pi };
        bool connected = isPinConnected(pinId);
        drawPin(c, screenPos, pin.type, connected, pin.kind == PinKind::Output);

        // Pin label
        if (glyphCache_) {
            f32 labelX;
            if (pin.kind == PinKind::Input) {
                labelX = screenPos.x + kPinRadius * zoom_ + 4.0f * zoom_;
            } else {
                i32 textW = glyphCache_->measureText(pin.name);
                labelX = screenPos.x - kPinRadius * zoom_ - 4.0f * zoom_ - static_cast<f32>(textW);
            }
            f32 labelY = screenPos.y - 6.0f * zoom_;
            c->drawText({labelX, labelY}, pin.name, {200, 200, 200, 255});
        }
    }
}

void NodeEditor::drawPin(ink::Canvas* c, Point pos, PinType type, bool connected, bool isOutput) {
    f32 r = kPinRadius * zoom_;
    Color color = pinColor(type);

    if (connected) {
        // Filled circle (approximated with a small filled rect for now)
        c->fillRect({pos.x - r, pos.y - r, r * 2, r * 2}, color);
        // Draw a slightly smaller inner rect to make it look more circular
        f32 ir = r * 0.7f;
        c->fillRect({pos.x - ir, pos.y - ir, ir * 2, ir * 2}, lighten(color, 0.3f));
    } else {
        // Hollow circle (approximated with stroke rect)
        c->strokeRect({pos.x - r, pos.y - r, r * 2, r * 2}, color, 2.0f);
    }
}

// ============================================================================
// Color Helpers
// ============================================================================

Color NodeEditor::pinColor(PinType type) const {
    switch (type) {
        case PinType::Float:  return {100, 200, 100, 255};  // green
        case PinType::Int:    return {80, 180, 220, 255};    // cyan
        case PinType::Bool:   return {200, 80, 80, 255};     // red
        case PinType::String: return {200, 140, 220, 255};   // purple
        case PinType::Color:  return {220, 200, 80, 255};    // yellow
        case PinType::Any:    return {180, 180, 180, 255};   // gray
        default:              return {180, 180, 180, 255};
    }
}

Color NodeEditor::darken(Color c, f32 factor) const {
    return {
        static_cast<u8>(c.r * (1.0f - factor)),
        static_cast<u8>(c.g * (1.0f - factor)),
        static_cast<u8>(c.b * (1.0f - factor)),
        c.a
    };
}

Color NodeEditor::lighten(Color c, f32 factor) const {
    return {
        static_cast<u8>(std::min(255.0f, c.r + (255 - c.r) * factor)),
        static_cast<u8>(std::min(255.0f, c.g + (255 - c.g) * factor)),
        static_cast<u8>(std::min(255.0f, c.b + (255 - c.b) * factor)),
        c.a
    };
}

bool NodeEditor::isPinConnected(PinId pin) const {
    for (auto& conn : connections_) {
        if (conn.from == pin || conn.to == pin) return true;
    }
    return false;
}

} // namespace synapse
