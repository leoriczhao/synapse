#include "synapse/node_editor.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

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
// Construction / Setup
// ============================================================================

NodeEditor::NodeEditor() {
    viewX_ = 400;
    viewY_ = 300;
}

NodeEditor::~NodeEditor() = default;

void NodeEditor::setGlyphCache(ink::GlyphCache* cache) {
    glyphCache_ = cache;
    // Propagate to all existing surfaces
    if (compositeSurface_) compositeSurface_->setGlyphCache(cache);
    if (gridSurface_)      gridSurface_->setGlyphCache(cache);
    if (contentSurface_)   contentSurface_->setGlyphCache(cache);
    if (overlaySurface_)   overlaySurface_->setGlyphCache(cache);
    invalidateAll();
}

void NodeEditor::resize(i32 w, i32 h) {
    if (vpW_ == w && vpH_ == h) return;
    vpW_ = w;
    vpH_ = h;
    // Destroy all surfaces so they get recreated at new size
    compositeSurface_.reset();
    gridSurface_.reset();
    contentSurface_.reset();
    overlaySurface_.reset();
    gridSnap_.reset();
    contentSnap_.reset();
    overlaySnap_.reset();
    invalidateAll();
}

// ============================================================================
// Data Manipulation
// ============================================================================

NodeId NodeEditor::addNode(const std::string& title, f32 x, f32 y, Color titleColor) {
    NodeId id = nextNodeId_++;
    Node node;
    node.id = id;
    node.title = title;
    node.x = x;
    node.y = y;
    node.titleColor = titleColor;
    layoutNode(node);
    nodeMap_.emplace(id, std::move(node));
    zOrder_.push_back(id);
    rebuildDrawOrder();
    invalidateContent();
    return id;
}

PinId NodeEditor::addPin(NodeId nodeId, const std::string& name,
                         PinKind kind, PinType type) {
    auto it = nodeMap_.find(nodeId);
    if (it == nodeMap_.end()) return kInvalidPin;

    PinId id = nextPinId_++;
    Pin pin;
    pin.id = id;
    pin.owner = nodeId;
    pin.name = name;
    pin.kind = kind;
    pin.type = type;
    pinMap_.emplace(id, std::move(pin));

    if (kind == PinKind::Input) {
        it->second.inputs.push_back(id);
    } else {
        it->second.outputs.push_back(id);
    }
    layoutNode(it->second);
    rebuildDrawOrder();
    invalidateContent();
    return id;
}

LinkId NodeEditor::addLink(PinId from, PinId to) {
    auto itFrom = pinMap_.find(from);
    auto itTo   = pinMap_.find(to);
    if (itFrom == pinMap_.end() || itTo == pinMap_.end()) return kInvalidLink;
    if (itFrom->second.kind != PinKind::Output) return kInvalidLink;
    if (itTo->second.kind   != PinKind::Input)  return kInvalidLink;
    if (itFrom->second.owner == itTo->second.owner) return kInvalidLink;

    // Only one link per input pin
    for (auto& link : links_) {
        if (link.to == to) return kInvalidLink;
    }

    LinkId id = nextLinkId_++;
    Link link;
    link.id = id;
    link.from = from;
    link.to = to;
    links_.push_back(link);
    invalidateContent();
    return id;
}

void NodeEditor::removeNode(NodeId id) {
    auto it = nodeMap_.find(id);
    if (it == nodeMap_.end()) return;

    std::vector<PinId> deadPins;
    for (auto pid : it->second.inputs)  deadPins.push_back(pid);
    for (auto pid : it->second.outputs) deadPins.push_back(pid);

    links_.erase(
        std::remove_if(links_.begin(), links_.end(),
            [&](const Link& l) {
                for (auto pid : deadPins) {
                    if (l.from == pid || l.to == pid) return true;
                }
                return false;
            }),
        links_.end());

    for (auto pid : deadPins) {
        pinMap_.erase(pid);
    }

    nodeMap_.erase(it);
    zOrder_.erase(std::remove(zOrder_.begin(), zOrder_.end(), id), zOrder_.end());

    if (selectedNode_ == id) selectedNode_ = kInvalidNode;
    rebuildDrawOrder();
    invalidateContent();
}

void NodeEditor::removeLink(LinkId id) {
    links_.erase(
        std::remove_if(links_.begin(), links_.end(),
            [id](const Link& l) { return l.id == id; }),
        links_.end());
    invalidateContent();
}

// ============================================================================
// Queries
// ============================================================================

const Node* NodeEditor::findNode(NodeId id) const {
    auto it = nodeMap_.find(id);
    return it != nodeMap_.end() ? &it->second : nullptr;
}

const Pin* NodeEditor::findPin(PinId id) const {
    auto it = pinMap_.find(id);
    return it != pinMap_.end() ? &it->second : nullptr;
}

const Link* NodeEditor::findLink(LinkId id) const {
    for (auto& l : links_) {
        if (l.id == id) return &l;
    }
    return nullptr;
}

// ============================================================================
// Draw order
// ============================================================================

void NodeEditor::rebuildDrawOrder() {
    drawOrder_.clear();
    drawOrder_.reserve(zOrder_.size());
    for (auto nid : zOrder_) {
        auto it = nodeMap_.find(nid);
        if (it != nodeMap_.end()) {
            drawOrder_.push_back(it->second);
        }
    }
}

void NodeEditor::bringToFront(NodeId id) {
    auto it = std::find(zOrder_.begin(), zOrder_.end(), id);
    if (it != zOrder_.end()) {
        zOrder_.erase(it);
        zOrder_.push_back(id);
        rebuildDrawOrder();
    }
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
    i32 maxPins = std::max(static_cast<i32>(node.inputs.size()),
                           static_cast<i32>(node.outputs.size()));
    node.titleBarH = kTitleBarH;
    node.h = kTitleBarH + kNodePadding + maxPins * kPinSpacing + kNodePadding;
    if (maxPins == 0) node.h = kTitleBarH + kNodePadding * 2;
}

Point NodeEditor::pinWorldPos(PinId pinId) const {
    auto pit = pinMap_.find(pinId);
    if (pit == pinMap_.end()) return {0, 0};
    auto& pin = pit->second;

    auto nit = nodeMap_.find(pin.owner);
    if (nit == nodeMap_.end()) return {0, 0};
    auto& node = nit->second;

    i32 idx = 0;
    const auto& list = (pin.kind == PinKind::Input) ? node.inputs : node.outputs;
    for (auto pid : list) {
        if (pid == pinId) break;
        idx++;
    }

    f32 y = node.y + kTitleBarH + kNodePadding + idx * kPinSpacing + kPinSpacing * 0.5f;

    if (pin.kind == PinKind::Input) {
        return { node.x, y };
    } else {
        return { node.x + node.w, y };
    }
}

// ============================================================================
// Hit Testing
// ============================================================================

NodeId NodeEditor::hitTestNode(f32 wx, f32 wy) const {
    for (i32 i = static_cast<i32>(zOrder_.size()) - 1; i >= 0; i--) {
        auto it = nodeMap_.find(zOrder_[i]);
        if (it == nodeMap_.end()) continue;
        auto& node = it->second;
        if (wx >= node.x && wx <= node.x + node.w &&
            wy >= node.y && wy <= node.y + node.h) {
            return node.id;
        }
    }
    return kInvalidNode;
}

PinId NodeEditor::hitTestPin(f32 wx, f32 wy) const {
    f32 hitRadius = kPinRadius * 2.5f;
    for (auto& [pid, pin] : pinMap_) {
        Point pos = pinWorldPos(pid);
        f32 dx = wx - pos.x;
        f32 dy = wy - pos.y;
        if (dx * dx + dy * dy <= hitRadius * hitRadius) {
            return pid;
        }
    }
    return kInvalidPin;
}

// ============================================================================
// Events
// ============================================================================

void NodeEditor::mouseDown(i32 x, i32 y, i32 button) {
    Point world = screenToWorld(static_cast<f32>(x), static_cast<f32>(y));

    if (button == 1) {
        PinId pin = hitTestPin(world.x, world.y);
        if (pin != kInvalidPin) {
            drag_ = Drag::Link;
            dragPin_ = pin;
            dragEnd_ = world;
            invalidateOverlay();
            return;
        }

        NodeId nid = hitTestNode(world.x, world.y);
        if (nid != kInvalidNode) {
            drag_ = Drag::Node;
            dragNodeId_ = nid;
            dragStartX_ = world.x;
            dragStartY_ = world.y;
            auto* node = const_cast<Node*>(findNode(nid));
            if (node) {
                dragNodeOrigX_ = node->x;
                dragNodeOrigY_ = node->y;
            }
            selectedNode_ = nid;
            bringToFront(nid);
            invalidateContent();
            return;
        }

        selectedNode_ = kInvalidNode;
        invalidateContent();
    }

    if (button == 2) {
        drag_ = Drag::Pan;
        dragStartX_ = static_cast<f32>(x);
        dragStartY_ = static_cast<f32>(y);
        dragViewOrigX_ = viewX_;
        dragViewOrigY_ = viewY_;
    }
}

void NodeEditor::mouseMove(i32 x, i32 y) {
    Point world = screenToWorld(static_cast<f32>(x), static_cast<f32>(y));

    switch (drag_) {
        case Drag::Node: {
            f32 dx = world.x - dragStartX_;
            f32 dy = world.y - dragStartY_;
            auto it = nodeMap_.find(dragNodeId_);
            if (it != nodeMap_.end()) {
                it->second.x = dragNodeOrigX_ + dx;
                it->second.y = dragNodeOrigY_ + dy;
                rebuildDrawOrder();
            }
            invalidateContent();
            break;
        }
        case Drag::Pan: {
            viewX_ = dragViewOrigX_ + (static_cast<f32>(x) - dragStartX_);
            viewY_ = dragViewOrigY_ + (static_cast<f32>(y) - dragStartY_);
            // Pan changes everything visible
            invalidateAll();
            break;
        }
        case Drag::Link: {
            dragEnd_ = world;
            invalidateOverlay();
            break;
        }
        default:
            break;
    }
}

void NodeEditor::mouseUp(i32 x, i32 y, i32 button) {
    if (drag_ == Drag::Link && button == 1) {
        Point world = screenToWorld(static_cast<f32>(x), static_cast<f32>(y));
        PinId target = hitTestPin(world.x, world.y);

        if (target != kInvalidPin && target != dragPin_) {
            auto* srcPin = findPin(dragPin_);
            auto* dstPin = findPin(target);
            if (srcPin && dstPin) {
                if (srcPin->kind == PinKind::Output && dstPin->kind == PinKind::Input) {
                    addLink(dragPin_, target);
                } else if (srcPin->kind == PinKind::Input && dstPin->kind == PinKind::Output) {
                    addLink(target, dragPin_);
                }
            }
        }
        invalidateOverlay();
    }

    drag_ = Drag::None;
    dragNodeId_ = kInvalidNode;
    dragPin_ = kInvalidPin;
    // Clear overlay when drag ends
    invalidateOverlay();
}

void NodeEditor::mouseWheel(i32 x, i32 y, i32 delta) {
    f32 factor = (delta > 0) ? 1.1f : 1.0f / 1.1f;
    f32 newZoom = zoom_ * factor;
    newZoom = std::max(kMinZoom, std::min(kMaxZoom, newZoom));

    f32 mx = static_cast<f32>(x);
    f32 my = static_cast<f32>(y);
    viewX_ = mx - (mx - viewX_) * (newZoom / zoom_);
    viewY_ = my - (my - viewY_) * (newZoom / zoom_);
    zoom_ = newZoom;
    invalidateAll();
}

void NodeEditor::keyPress(i32 keycode) {
    if (keycode == 119 && selectedNode_ != kInvalidNode) {
        removeNode(selectedNode_);
    }
    if (keycode == 110) {
        viewX_ = static_cast<f32>(vpW_) / 2.0f;
        viewY_ = static_cast<f32>(vpH_) / 2.0f;
        zoom_ = 1.0f;
        invalidateAll();
    }
}

// ============================================================================
// Surface Management
// ============================================================================

void NodeEditor::ensureSurfaces() {
    if (vpW_ <= 0 || vpH_ <= 0) return;

    auto attachGlyphs = [this](ink::Surface* s) {
        if (s && glyphCache_) s->setGlyphCache(glyphCache_);
    };

    if (!compositeSurface_) {
        compositeSurface_ = ink::Surface::MakeAuto(vpW_, vpH_);
        attachGlyphs(compositeSurface_.get());
    }
    if (!gridSurface_) {
        // Grid is static -- CPU raster, rendered once and cached
        gridSurface_ = ink::Surface::MakeRaster(vpW_, vpH_);
        attachGlyphs(gridSurface_.get());
        dirtyGrid_ = true;
    }
    if (!contentSurface_) {
        contentSurface_ = ink::Surface::MakeAuto(vpW_, vpH_);
        attachGlyphs(contentSurface_.get());
        dirtyContent_ = true;
    }
    if (!overlaySurface_) {
        overlaySurface_ = ink::Surface::MakeAuto(vpW_, vpH_);
        attachGlyphs(overlaySurface_.get());
        dirtyOverlay_ = true;
    }
}

bool NodeEditor::rendersToScreen() const {
    return compositeSurface_ && compositeSurface_->isGPU();
}

ink::PixelData NodeEditor::getPixels() const {
    if (!compositeSurface_) return {};
    return compositeSurface_->getPixelData();
}

// ============================================================================
// Layered Rendering
// ============================================================================

void NodeEditor::paint() {
    if (vpW_ <= 0 || vpH_ <= 0) return;
    ensureSurfaces();
    if (!compositeSurface_) return;

    // 1. Render dirty layers
    if (dirtyGrid_)    paintGrid();
    if (dirtyContent_) paintContent();
    if (dirtyOverlay_) paintOverlay();

    // 2. Composite all layers
    composite();

    dirtyComposite_ = false;
}

void NodeEditor::paintGrid() {
    if (!gridSurface_) return;
    auto* c = gridSurface_->canvas();
    gridSurface_->beginFrame();

    // Background
    f32 fw = static_cast<f32>(vpW_);
    f32 fh = static_cast<f32>(vpH_);
    c->fillRect({0, 0, fw, fh}, {28, 28, 28, 255});

    // Grid lines
    drawGrid(c);

    gridSurface_->endFrame();
    gridSurface_->flush();
    gridSnap_ = gridSurface_->makeSnapshot();
    dirtyGrid_ = false;
}

void NodeEditor::paintContent() {
    if (!contentSurface_) return;
    auto* c = contentSurface_->canvas();
    contentSurface_->beginFrame();

    // Transparent background (content composites on top of grid)
    f32 fw = static_cast<f32>(vpW_);
    f32 fh = static_cast<f32>(vpH_);
    c->fillRect({0, 0, fw, fh}, {0, 0, 0, 0});

    // Links
    drawLinks(c);

    // Nodes (in draw order)
    for (auto& node : drawOrder_) {
        drawNode(c, node, node.id == selectedNode_);
    }

    contentSurface_->endFrame();
    contentSurface_->flush();
    contentSnap_ = contentSurface_->makeSnapshot();
    dirtyContent_ = false;
}

void NodeEditor::paintOverlay() {
    if (!overlaySurface_) return;
    auto* c = overlaySurface_->canvas();
    overlaySurface_->beginFrame();

    // Transparent background
    f32 fw = static_cast<f32>(vpW_);
    f32 fh = static_cast<f32>(vpH_);
    c->fillRect({0, 0, fw, fh}, {0, 0, 0, 0});

    // Drag link preview
    if (drag_ == Drag::Link) {
        drawDragLink(c);
    }

    overlaySurface_->endFrame();
    overlaySurface_->flush();
    overlaySnap_ = overlaySurface_->makeSnapshot();
    dirtyOverlay_ = false;
}

void NodeEditor::composite() {
    auto* c = compositeSurface_->canvas();
    compositeSurface_->beginFrame();

    // Stack layers bottom-to-top via drawImage
    if (gridSnap_)    c->drawImage(gridSnap_, 0, 0);
    if (contentSnap_) c->drawImage(contentSnap_, 0, 0);
    if (overlaySnap_) c->drawImage(overlaySnap_, 0, 0);

    compositeSurface_->endFrame();
    compositeSurface_->flush();
}

// ============================================================================
// Drawing: Grid
// ============================================================================

void NodeEditor::drawGrid(ink::Canvas* c) {
    Color gridMinor = {40, 40, 40, 255};
    Color gridMajor = {52, 52, 52, 255};

    f32 gridSize = kGridSize * zoom_;
    f32 majorEvery = 5.0f;

    f32 startX = std::fmod(viewX_, gridSize);
    f32 startY = std::fmod(viewY_, gridSize);
    if (startX < 0) startX += gridSize;
    if (startY < 0) startY += gridSize;

    f32 fw = static_cast<f32>(vpW_);
    f32 fh = static_cast<f32>(vpH_);

    for (f32 x = startX; x < fw; x += gridSize) {
        f32 worldX = (x - viewX_) / zoom_;
        f32 gi = worldX / kGridSize;
        bool major = std::fabs(gi - std::round(gi)) < 0.01f &&
                     std::fabs(std::fmod(std::round(gi), majorEvery)) < 0.01f;
        c->drawLine({x, 0}, {x, fh}, major ? gridMajor : gridMinor, 1.0f);
    }

    for (f32 y = startY; y < fh; y += gridSize) {
        f32 worldY = (y - viewY_) / zoom_;
        f32 gi = worldY / kGridSize;
        bool major = std::fabs(gi - std::round(gi)) < 0.01f &&
                     std::fabs(std::fmod(std::round(gi), majorEvery)) < 0.01f;
        c->drawLine({0, y}, {fw, y}, major ? gridMajor : gridMinor, 1.0f);
    }
}

// ============================================================================
// Drawing: Links
// ============================================================================

void NodeEditor::drawLinks(ink::Canvas* c) {
    for (auto& link : links_) {
        Point fromPos = pinWorldPos(link.from);
        Point toPos   = pinWorldPos(link.to);
        Point fromScr = worldToScreen(fromPos.x, fromPos.y);
        Point toScr   = worldToScreen(toPos.x, toPos.y);

        auto* pin = findPin(link.from);
        Color color = pin ? pinColor(pin->type) : Color{180, 180, 180, 255};

        drawBezier(c, fromScr, toScr, color, 2.5f * zoom_);
    }
}

void NodeEditor::drawDragLink(ink::Canvas* c) {
    if (dragPin_ == kInvalidPin) return;

    Point pinPos = pinWorldPos(dragPin_);
    Point fromScr = worldToScreen(pinPos.x, pinPos.y);
    Point toScr   = worldToScreen(dragEnd_.x, dragEnd_.y);

    auto* pin = findPin(dragPin_);
    if (!pin) return;
    Color color = pinColor(pin->type);
    color.a = 160;

    if (pin->kind == PinKind::Input) {
        std::swap(fromScr, toScr);
    }

    drawBezier(c, fromScr, toScr, color, 2.0f * zoom_);
}

void NodeEditor::drawBezier(ink::Canvas* c, Point p0, Point p3,
                             Color color, f32 width) {
    f32 dx = std::fabs(p3.x - p0.x);
    f32 tangentLen = std::max(50.0f * zoom_, dx * 0.5f);

    Point p1 = { p0.x + tangentLen, p0.y };
    Point p2 = { p3.x - tangentLen, p3.y };

    constexpr i32 segments = 40;
    Point pts[segments + 1];
    for (i32 i = 0; i <= segments; i++) {
        f32 t = static_cast<f32>(i) / static_cast<f32>(segments);
        f32 u = 1.0f - t;
        f32 uu = u * u;
        f32 uuu = uu * u;
        f32 tt = t * t;
        f32 ttt = tt * t;

        pts[i].x = uuu * p0.x + 3.0f * uu * t * p1.x + 3.0f * u * tt * p2.x + ttt * p3.x;
        pts[i].y = uuu * p0.y + 3.0f * uu * t * p1.y + 3.0f * u * tt * p2.y + ttt * p3.y;
    }

    c->drawPolyline(pts, segments + 1, color, width);
}

// ============================================================================
// Drawing: Nodes
// ============================================================================

void NodeEditor::drawNode(ink::Canvas* c, const Node& node, bool selected) {
    Point tl = worldToScreen(node.x, node.y);
    f32 w = node.w * zoom_;
    f32 h = node.h * zoom_;
    f32 titleH = kTitleBarH * zoom_;

    if (selected) {
        Color glow = {255, 176, 50, 60};
        f32 g = 4.0f * zoom_;
        c->fillRect({tl.x - g, tl.y - g, w + g * 2, h + g * 2}, glow);
    }

    c->fillRect({tl.x, tl.y, w, h}, node.color);
    c->fillRect({tl.x, tl.y, w, titleH}, node.titleColor);

    if (glyphCache_) {
        f32 textX = tl.x + 8.0f * zoom_;
        f32 textY = tl.y + 5.0f * zoom_;
        c->drawText({textX, textY}, node.title, {230, 230, 230, 255});
    }

    Color border = selected ? Color{255, 176, 50, 255} : Color{75, 75, 75, 255};
    c->strokeRect({tl.x, tl.y, w, h}, border, 1.5f);

    c->drawLine({tl.x, tl.y + titleH}, {tl.x + w, tl.y + titleH},
                {75, 75, 75, 255}, 1.0f);

    for (auto pid : node.inputs) {
        auto* pin = findPin(pid);
        if (!pin) continue;
        Point wpos = pinWorldPos(pid);
        Point spos = worldToScreen(wpos.x, wpos.y);
        bool conn = isPinConnected(pid);
        drawPin(c, spos, pin->type, conn);

        if (glyphCache_) {
            f32 labelX = spos.x + kPinRadius * zoom_ + 4.0f * zoom_;
            f32 labelY = spos.y - 6.0f * zoom_;
            c->drawText({labelX, labelY}, pin->name, {200, 200, 200, 255});
        }
    }

    for (auto pid : node.outputs) {
        auto* pin = findPin(pid);
        if (!pin) continue;
        Point wpos = pinWorldPos(pid);
        Point spos = worldToScreen(wpos.x, wpos.y);
        bool conn = isPinConnected(pid);
        drawPin(c, spos, pin->type, conn);

        if (glyphCache_) {
            i32 textW = glyphCache_->measureText(pin->name);
            f32 labelX = spos.x - kPinRadius * zoom_ - 4.0f * zoom_ - static_cast<f32>(textW);
            f32 labelY = spos.y - 6.0f * zoom_;
            c->drawText({labelX, labelY}, pin->name, {200, 200, 200, 255});
        }
    }
}

void NodeEditor::drawPin(ink::Canvas* c, Point pos, PinType type, bool connected) {
    f32 r = kPinRadius * zoom_;
    Color color = pinColor(type);

    if (connected) {
        c->fillRect({pos.x - r, pos.y - r, r * 2, r * 2}, color);
        f32 ir = r * 0.6f;
        c->fillRect({pos.x - ir, pos.y - ir, ir * 2, ir * 2}, lighten(color, 0.35f));
    } else {
        c->strokeRect({pos.x - r, pos.y - r, r * 2, r * 2}, color, 2.0f);
    }
}

// ============================================================================
// Color Helpers
// ============================================================================

Color NodeEditor::pinColor(PinType type) const {
    switch (type) {
        case PinType::Flow:   return {220, 220, 220, 255};
        case PinType::Float:  return {100, 200, 100, 255};
        case PinType::Int:    return {80, 180, 220, 255};
        case PinType::Bool:   return {200, 80, 80, 255};
        case PinType::String: return {200, 140, 220, 255};
        case PinType::Color:  return {220, 200, 80, 255};
        case PinType::Any:    return {180, 180, 180, 255};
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
    for (auto& link : links_) {
        if (link.from == pin || link.to == pin) return true;
    }
    return false;
}

} // namespace synapse
