#include "editor.h"
#include "controller.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <random>

namespace Steinberg {
namespace Vst {

using namespace VSTGUI;
using namespace yarrrgnome;

namespace duieditor {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr int kEditorWidth = 1000;
constexpr int kEditorHeight = 772;

const CColor kBackground(18, 22, 29);
const CColor kPanel(27, 33, 43);
const CColor kPanelBorder(47, 57, 72);
const CColor kText(230, 237, 245);
const CColor kDimText(138, 152, 172);
const CColor kAccent(73, 214, 232);
const CColor kColorA(255, 180, 84);
const CColor kColorB(127, 168, 255);
const CColor kTrack(58, 70, 88);
const CColor kHatRed(178, 44, 46);
const CColor kHatBlue(52, 108, 200);

SharedPointer<CFontDesc> fontTitle = VSTGUI::owned(new CFontDesc("Segoe UI", 18, kBoldFace));
SharedPointer<CFontDesc> fontSection = VSTGUI::owned(new CFontDesc("Segoe UI", 11, kBoldFace));
SharedPointer<CFontDesc> fontLabel = VSTGUI::owned(new CFontDesc("Segoe UI", 9));
SharedPointer<CFontDesc> fontValue = VSTGUI::owned(new CFontDesc("Segoe UI", 9, kBoldFace));

void strokePoly(CDrawContext* context, const std::vector<std::pair<CCoord, CCoord>>& points,
                const CColor& color, CCoord width) {
    if (points.size() < 2) return;
    context->setFrameColor(color);
    context->setLineWidth(width);
    for (size_t i = 1; i < points.size(); ++i) {
        context->drawLine(CPoint(points[i - 1].first, points[i - 1].second),
                          CPoint(points[i].first, points[i].second));
    }
}

void drawArcPoly(CDrawContext* context, CCoord cx, CCoord cy, CCoord radius,
                 float startDeg, float endDeg, const CColor& color, CCoord width, int segments = 40) {
    std::vector<std::pair<CCoord, CCoord>> pts;
    pts.reserve(segments + 1);
    for (int i = 0; i <= segments; ++i) {
        float a = (startDeg + (endDeg - startDeg) * static_cast<float>(i) / segments) * kPi / 180.f;
        pts.emplace_back(cx + radius * std::cos(a), cy + radius * std::sin(a));
    }
    strokePoly(context, pts, color, width);
}

// Procedural gnome figure in a nominal 64x44 box, scaled by `scale`. `glow`
// (0..1) brightens the eyes from dim maroon to hot red and, when `greenAtMax`
// is set, shifts them to green at maximum glow. `hat` colors the pointed hat:
// red for Yard 1, blue for Yard 2. Shared by the large output gnome and the
// small jumping gnome groups.
void drawGnomeFigure(CDrawContext* context, CCoord left, CCoord top, float scale, float glow,
                     CColor hat = kHatRed, bool greenAtMax = false) {
    auto X = [&](float x) { return left + static_cast<CCoord>(x * scale); };
    auto Y = [&](float y) { return top + static_cast<CCoord>(y * scale); };

    // Coat / shoulders.
    context->setFillColor(CColor(54, 84, 110));
    context->drawRect(CRect(X(20), Y(36), X(44), Y(44)), kDrawFilled);

    // Pointed hat (scanline triangle). Line count follows the scale so the
    // triangle stays solid when the gnome is drawn large.
    context->setFrameColor(hat);
    context->setLineWidth(std::max(1.f, 1.6f * scale));
    const int hatLines = std::max(20, static_cast<int>(24.f * scale));
    for (int i = 0; i <= hatLines; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(hatLines);
        const CCoord y = Y(1.f + 20.f * t);
        const CCoord half = (1.5f + 15.f * t) * scale;
        context->drawLine(CPoint(X(32) - half, y), CPoint(X(32) + half, y));
    }

    // Face.
    context->setFillColor(CColor(240, 204, 166));
    context->drawEllipse(CRect(X(20), Y(18), X(44), Y(36)), kDrawFilled);

    // Hat brim (darker shade of the hat color).
    context->setFillColor(CColor(static_cast<uint8_t>(hat.red * 0.78f),
                                 static_cast<uint8_t>(hat.green * 0.72f),
                                 static_cast<uint8_t>(hat.blue * 0.76f)));
    context->drawEllipse(CRect(X(13), Y(17), X(51), Y(24)), kDrawFilled);

    // Beard.
    context->setFillColor(CColor(224, 230, 238));
    context->drawEllipse(CRect(X(17), Y(27), X(47), Y(43)), kDrawFilled);

    // Nose.
    context->setFillColor(CColor(226, 160, 132));
    context->drawEllipse(CRect(X(28), Y(26), X(36), Y(34)), kDrawFilled);

    // Eyes: dim maroon when quiet, glowing bright red when loud, turning green
    // at maximum glow for the output gnome.
    const float g = std::clamp(glow, 0.f, 1.f);
    const float greenMix = greenAtMax ? std::clamp((g - 0.82f) / 0.18f, 0.f, 1.f) : 0.f;
    auto mixGreen = [greenMix](CColor c) {
        const CColor green(90, 255, 130);
        return CColor(static_cast<uint8_t>(c.red + (green.red - c.red) * greenMix),
                      static_cast<uint8_t>(c.green + (green.green - c.green) * greenMix),
                      static_cast<uint8_t>(c.blue + (green.blue - c.blue) * greenMix),
                      c.alpha);
    };
    const CColor dimEye(78, 28, 24);
    const CColor hotEye(255, 58, 44);
    const CColor eyeColor = mixGreen(CColor(
        static_cast<uint8_t>(dimEye.red + (hotEye.red - dimEye.red) * g),
        static_cast<uint8_t>(dimEye.green + (hotEye.green - dimEye.green) * g),
        static_cast<uint8_t>(dimEye.blue + (hotEye.blue - dimEye.blue) * g)));
    const CCoord eyeX[2] = {X(26.5f), X(37.5f)};
    const CCoord eyeY = Y(24.5f);
    if (g > 0.02f) {
        for (int e = 0; e < 2; ++e) {
            for (int ring = 3; ring >= 1; --ring) {
                const CCoord rad = (2.2f + (2.6f * ring) * g) * scale;
                const uint8_t alpha = static_cast<uint8_t>(
                    std::clamp((8.f + 24.f * ring) * g, 0.f, 120.f));
                context->setFillColor(mixGreen(CColor(255, 46, 30, alpha)));
                context->drawEllipse(CRect(eyeX[e] - rad, eyeY - rad,
                                           eyeX[e] + rad, eyeY + rad), kDrawFilled);
            }
        }
    }
    for (int e = 0; e < 2; ++e) {
        const CCoord r = 2.1f * scale;
        context->setFillColor(eyeColor);
        context->drawEllipse(CRect(eyeX[e] - r, eyeY - r, eyeX[e] + r, eyeY + r), kDrawFilled);
        if (g > 0.45f) {
            const uint8_t hotAlpha = static_cast<uint8_t>(
                std::clamp((g - 0.45f) * 300.f, 0.f, 210.f));
            const CCoord hot = 0.8f * scale;
            context->setFillColor(mixGreen(CColor(255, 190, 150, hotAlpha)));
            context->drawEllipse(CRect(eyeX[e] - hot, eyeY - hot,
                                       eyeX[e] + hot, eyeY + hot), kDrawFilled);
        }
    }
}
} // namespace

class Knob : public CControl {
public:
    Knob(const CRect& size, EditController* controller, ParamID id,
         const std::string& label, CColor accent)
    : CControl(size, nullptr, static_cast<int32_t>(id))
    , controller_(controller)
    , id_(id)
    , label_(label)
    , accent_(accent) {
        setMin(0.f);
        setMax(1.f);
        setDefaultValue(static_cast<float>(plainToNormalized(id, paramInfo(id).defaultPlain)));
        setValue(getDefaultValue());
    }

    CLASS_METHODS_NOCOPY(Knob, CControl)

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        const CCoord cx = (r.left + r.right) * 0.5f;
        const CCoord topLabel = r.top + 1;
        const CCoord bottomLabel = r.bottom - 14;
        const CCoord cy = (topLabel + 14 + bottomLabel) * 0.5f;
        const CCoord radius = std::min((bottomLabel - topLabel - 14) * 0.5f - 2.f,
                                       r.getWidth() * 0.34f);

        context->setFillColor(kPanel);
        context->drawRect(r, kDrawFilled);

        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        CRect labelRect(r.left, topLabel, r.right, topLabel + 14);
        context->drawString(label_.c_str(), labelRect, kCenterText);

        drawArcPoly(context, cx, cy, radius, 135.f, 405.f, kTrack, 3.f);
        const float t = std::clamp(getValue(), 0.f, 1.f);
        if (t > 0.001f) {
            drawArcPoly(context, cx, cy, radius, 135.f, 135.f + 270.f * t, accent_, 3.f,
                        std::max(2, static_cast<int>(40.f * t)));
        }
        const float angle = (135.f + 270.f * t) * kPi / 180.f;
        strokePoly(context,
                   {{cx + radius * 0.25f * std::cos(angle), cy + radius * 0.25f * std::sin(angle)},
                    {cx + radius * 0.85f * std::cos(angle), cy + radius * 0.85f * std::sin(angle)}},
                   kText, 2.f);
        CRect knobCenter(cx - 3, cy - 3, cx + 3, cy + 3);
        context->setFillColor(kText);
        context->drawEllipse(knobCenter, kDrawFilled);

        const double plain = normalizedToPlain(id_, static_cast<double>(t));
        const std::string valueText = formatParamValue(id_, plain);
        context->setFont(fontValue);
        context->setFontColor(kText);
        CRect valueRect(r.left, bottomLabel, r.right, bottomLabel + 13);
        context->drawString(valueText.c_str(), valueRect, kCenterText);

        if (isEditing()) {
            context->setFrameColor(accent_);
            context->setLineWidth(1.f);
            context->drawRect(r, kDrawStroked);
        }
    }

    void onMouseDownEvent(MouseDownEvent& event) override {
        if (event.buttonState.isLeft()) {
            if (!isEditing()) beginEdit();
            dragStartY_ = event.mousePosition.y;
            dragStartValue_ = getValue();
            event.consumed = true;
        } else if (event.buttonState.isRight()) {
            resetToDefault();
            event.consumed = true;
        }
    }

    void onMouseMoveEvent(MouseMoveEvent& event) override {
        if (isEditing() && event.buttonState.has(MouseButton::Left)) {
            const CCoord sensitivity = event.modifiers.is(ModifierKey::Shift) ? 600.f : 140.f;
            const float delta = static_cast<float>((dragStartY_ - event.mousePosition.y) / sensitivity);
            setValue(std::clamp(dragStartValue_ + delta, 0.f, 1.f));
            valueChanged();
            invalid();
            event.consumed = true;
        }
    }

    void onMouseUpEvent(MouseUpEvent& event) override {
        if (isEditing()) {
            endEdit();
            event.consumed = true;
        }
    }

    void onMouseCancelEvent(MouseCancelEvent& event) override {
        if (isEditing()) {
            setValue(dragStartValue_);
            valueChanged();
            endEdit();
            event.consumed = true;
        }
    }

    void onMouseWheelEvent(MouseWheelEvent& event) override {
        float newValue = std::clamp(getValue() + static_cast<float>(event.deltaY) * 0.01f, 0.f, 1.f);
        if (!isEditing()) beginEdit();
        setValue(newValue);
        valueChanged();
        if (!isEditing()) endEdit();
        invalid();
        event.consumed = true;
    }

    void beginEdit() override {
        CControl::beginEdit();
        if (controller_) controller_->beginEdit(id_);
    }

    void endEdit() override {
        if (controller_) controller_->endEdit(id_);
        CControl::endEdit();
    }

    void valueChanged() override {
        if (controller_) {
            controller_->setParamNormalized(id_, getValue());
            controller_->performEdit(id_, getValue());
        }
    }

    void resetToDefault() {
        if (!isEditing()) beginEdit();
        setValue(getDefaultValue());
        valueChanged();
        if (isEditing()) endEdit();
        invalid();
    }

    void syncFromController() {
        if (!controller_ || isEditing()) return;
        float norm = static_cast<float>(controller_->getParamNormalized(id_));
        if (std::abs(norm - getValue()) > 1e-5f) {
            setValue(norm);
            setDirty(true);
        }
    }

private:
    EditController* controller_;
    ParamID id_;
    std::string label_;
    CColor accent_;
    CCoord dragStartY_ = 0.f;
    float dragStartValue_ = 0.f;
};

class ShapeButton : public CControl {
public:
    ShapeButton(const CRect& size, EditController* controller, ParamID id,
                int valueIndex, const std::string& label, CColor accent)
    : CControl(size, nullptr, static_cast<int32_t>(id))
    , controller_(controller)
    , id_(id)
    , valueIndex_(valueIndex)
    , label_(label)
    , accent_(accent) {
        setValueNormalized(static_cast<float>(plainToNormalized(id, valueIndex)));
    }

    CLASS_METHODS_NOCOPY(ShapeButton, CControl)

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        const bool selected = std::abs(getValueNormalized() -
            static_cast<float>(plainToNormalized(id_, valueIndex_))) < 0.001f;
        context->setFillColor(selected ? accent_ : CColor(38, 46, 59));
        context->drawRect(r, kDrawFilled);
        context->setFrameColor(selected ? kText : kPanelBorder);
        context->setLineWidth(1.f);
        context->drawRect(r, kDrawStroked);
        context->setFont(fontLabel);
        context->setFontColor(selected ? CColor(14, 20, 28) : kText);
        context->drawString(label_.c_str(), r, kCenterText);
    }

    void onMouseDownEvent(MouseDownEvent& event) override {
        if (event.buttonState.isLeft()) {
            const float norm = static_cast<float>(plainToNormalized(id_, valueIndex_));
            if (controller_) {
                controller_->beginEdit(id_);
                controller_->setParamNormalized(id_, norm);
                controller_->performEdit(id_, norm);
                controller_->endEdit(id_);
            }
            setValueNormalized(norm);
            invalid();
            if (getParentView()) getParentView()->invalid();
            event.consumed = true;
        }
    }

    void syncFromController() {
        if (!controller_) return;
        float norm = static_cast<float>(controller_->getParamNormalized(id_));
        if (std::abs(norm - getValueNormalized()) > 1e-5f) {
            setValueNormalized(norm);
            setDirty(true);
        }
    }

private:
    EditController* controller_;
    ParamID id_;
    int valueIndex_;
    std::string label_;
    CColor accent_;
};

class ToggleButton : public CControl {
public:
    ToggleButton(const CRect& size, EditController* controller, ParamID id,
                 const std::string& label, CColor accent)
    : CControl(size, nullptr, static_cast<int32_t>(id))
    , controller_(controller)
    , id_(id)
    , label_(label)
    , accent_(accent) {
        setValueNormalized(static_cast<float>(plainToNormalized(id, paramInfo(id).defaultPlain)));
    }

    CLASS_METHODS_NOCOPY(ToggleButton, CControl)

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        const bool on = getValueNormalized() >= 0.5f;
        context->setFillColor(on ? accent_ : CColor(38, 46, 59));
        context->drawRect(r, kDrawFilled);
        context->setFrameColor(on ? kText : kPanelBorder);
        context->setLineWidth(1.f);
        context->drawRect(r, kDrawStroked);
        context->setFont(fontLabel);
        context->setFontColor(on ? CColor(14, 20, 28) : kText);
        context->drawString(label_.c_str(), r, kCenterText);
    }

    void onMouseDownEvent(MouseDownEvent& event) override {
        if (event.buttonState.isLeft()) {
            const float norm = getValueNormalized() >= 0.5f ? 0.f : 1.f;
            if (controller_) {
                controller_->beginEdit(id_);
                controller_->setParamNormalized(id_, norm);
                controller_->performEdit(id_, norm);
                controller_->endEdit(id_);
            }
            setValueNormalized(norm);
            invalid();
            event.consumed = true;
        }
    }

    void syncFromController() {
        if (!controller_) return;
        float norm = static_cast<float>(controller_->getParamNormalized(id_));
        if (std::abs(norm - getValueNormalized()) > 1e-5f) {
            setValueNormalized(norm);
            setDirty(true);
        }
    }

private:
    EditController* controller_;
    ParamID id_;
    std::string label_;
    CColor accent_;
};

// Momentary push button used for the header randomization actions
// (JUMP / SCURRY / CAT). Fires its callback on mouse-up inside the button.
class ActionButton : public CView {
public:
    ActionButton(const CRect& size, const std::string& label, CColor accent,
                 std::function<void()> onClick)
    : CView(size)
    , label_(label)
    , accent_(accent)
    , onClick_(std::move(onClick)) {
        setMouseEnabled(true);
    }

    CLASS_METHODS_NOCOPY(ActionButton, CView)

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        const bool active = pressed_ && inside_;
        context->setFillColor(active ? accent_ : CColor(38, 46, 59));
        context->drawRect(r, kDrawFilled);
        context->setFrameColor(active ? kText : accent_);
        context->setLineWidth(1.f);
        context->drawRect(r, kDrawStroked);
        context->setFont(fontValue);
        context->setFontColor(active ? CColor(14, 20, 28) : kText);
        context->drawString(label_.c_str(), r, kCenterText);
    }

    void onMouseDownEvent(MouseDownEvent& event) override {
        if (event.buttonState.isLeft()) {
            pressed_ = true;
            invalid();
            event.consumed = true;
        }
    }

    void onMouseMoveEvent(MouseMoveEvent& event) override {
        if (pressed_) {
            const bool inside = getViewSize().pointInside(event.mousePosition);
            if (inside != inside_) {
                inside_ = inside;
                invalid();
            }
            event.consumed = true;
        }
    }

    void onMouseUpEvent(MouseUpEvent& event) override {
        if (pressed_) {
            const bool fire = getViewSize().pointInside(event.mousePosition);
            pressed_ = false;
            inside_ = true;
            invalid();
            if (fire && onClick_) onClick_();
            event.consumed = true;
        }
    }

    void onMouseCancelEvent(MouseCancelEvent& event) override {
        if (pressed_) {
            pressed_ = false;
            inside_ = true;
            invalid();
            event.consumed = true;
        }
    }

private:
    std::string label_;
    CColor accent_;
    std::function<void()> onClick_;
    bool pressed_ = false;
    bool inside_ = true;
};

class WaveScope : public CView {
public:
    WaveScope(const CRect& size, EditController* controller, const ParamValues* params)
    : CView(size)
    , controller_(controller)
    , params_(params) {
        bank_.initialize(48000.f);
    }

    CLASS_METHODS_NOCOPY(WaveScope, CView)

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        context->setFillColor(CColor(12, 16, 22));
        context->drawRect(r, kDrawFilled);
        context->setFrameColor(kPanelBorder);
        context->setLineWidth(1.f);
        context->drawRect(r, kDrawStroked);

        // Grid (shifted down so the trace never crosses the header text)
        const CCoord midY = (r.top + r.bottom) * 0.5f + 8.f;
        const CCoord amp = (r.bottom - midY - 4.f) * 0.92f;
        for (int i = 1; i < 8; ++i) {
            CCoord x = r.left + r.getWidth() * i / 8.f;
            context->setFrameColor(CColor(32, 40, 52));
            context->setLineWidth(1.f);
            context->drawLine(CPoint(x, r.top + 2), CPoint(x, r.bottom - 2));
        }
        for (int i = -1; i <= 1; ++i) {
            CCoord y = midY + amp * i;
            context->setFrameColor(i == 0 ? CColor(48, 60, 76) : CColor(32, 40, 52));
            context->setLineWidth(1.f);
            context->drawLine(CPoint(r.left + 2, y), CPoint(r.right - 2, y));
        }

        const float aPhase = static_cast<float>(params_->get(pAPhase)) / 360.f;
        const float bPhase = static_cast<float>(params_->get(pBPhase)) / 360.f;
        const int aStart = params_->geti(pAStartShape);
        const int aEnd = params_->geti(pAEndShape);
        const int bStart = params_->geti(pBStartShape);
        const int bEnd = params_->geti(pBEndShape);
        const float morphA = params_->getf(pAMorph);
        const float morphB = params_->getf(pBMorph);
        const float balance = params_->getf(pBalance);
        const int mip = 3;

        const int numPoints = 384;
        std::vector<std::pair<CCoord, CCoord>> curveA, curveB, curveMix;
        curveA.reserve(numPoints + 1);
        curveB.reserve(numPoints + 1);
        curveMix.reserve(numPoints + 1);
        for (int i = 0; i <= numPoints; ++i) {
            const float phase = static_cast<float>(i) / numPoints;
            const CCoord x = r.left + 3 + (r.getWidth() - 6) * static_cast<float>(i) / numPoints;
            const float a = bank_.compositeAt(phase, aStart, aEnd, morphA, aPhase,
                                              bStart, bEnd, morphB, bPhase, 1.f, mip);
            const float b = bank_.compositeAt(phase, aStart, aEnd, morphA, aPhase,
                                              bStart, bEnd, morphB, bPhase, 0.f, mip);
            const float mix = balance * a + (1.f - balance) * b;
            curveA.emplace_back(x, midY - a * amp);
            curveB.emplace_back(x, midY - b * amp);
            curveMix.emplace_back(x, midY - mix * amp);
        }
        strokePoly(context, curveA, CColor(kColorA.red, kColorA.green, kColorA.blue, 120), 1.f);
        strokePoly(context, curveB, CColor(kColorB.red, kColorB.green, kColorB.blue, 120), 1.f);
        strokePoly(context, curveMix, kAccent, 2.f);

        char buf[160];
        std::snprintf(buf, sizeof(buf),
                      "YARD 1 + YARD 2 AVERAGE   |   YARD 1: %d%%   YARD 2: %d%%   |   Blank 1: %d%%   2: %d%%",
                      static_cast<int>(std::lround(balance * 100.f)),
                      static_cast<int>(std::lround((1.f - balance) * 100.f)),
                      static_cast<int>(std::lround(params_->getf(pABlank) * 100.f)),
                      static_cast<int>(std::lround(params_->getf(pBBlank) * 100.f)));
        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString(buf, CRect(r.left + 10, r.top + 5, r.right - 10, r.top + 20), kLeftText);
        context->drawString("YARD 1", CRect(r.right - 150, r.top + 5, r.right - 78, r.top + 16), kRightText);
        context->drawString("YARD 2", CRect(r.right - 70, r.top + 5, r.right - 10, r.top + 16), kRightText);
    }

    // Pull the controller's drawn cycles into the preview bank whenever they change.
    void syncCustomFromController(YarrrGnomeController* typed) {
        if (!typed) return;
        for (int gen = 0; gen < 2; ++gen) {
            const uint32_t rev = typed->customRevision(gen);
            if (rev != customRevision_[gen]) {
                customRevision_[gen] = rev;
                bank_.setCustomCycle(gen, typed->customCycle(gen));
                setDirty(true);
            }
        }
    }

private:
    EditController* controller_;
    const ParamValues* params_;
    WavetableBank bank_;
    uint32_t customRevision_[2] = {0, 0};
};

// Inline pencil sub-editor for one generator's custom single-cycle waveform.
// Click-drag paints amplitude against phase; fast drags are linearly interpolated
// so the stroke stays continuous. The cycle is committed to the controller on
// mouse-up (the controller rebuilds the band-limited tables in the processor).
class PencilEditor : public CView {
public:
    PencilEditor(const CRect& size, YarrrGnomeController* controller, int gen)
    : CView(size)
    , controller_(controller)
    , gen_(std::clamp(gen, 0, 1)) {
        if (controller_) {
            cycle_ = controller_->customCycle(gen_);
            revision_ = controller_->customRevision(gen_);
        } else {
            cycle_ = defaultCustomCycle();
        }
        setMouseEnabled(true);
    }

    CLASS_METHODS_NOCOPY(PencilEditor, CView)

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        const CRect tr = traceRect();
        const CRect rr = resetRect();

        context->setFillColor(CColor(12, 16, 22));
        context->drawRect(r, kDrawFilled);
        context->setFrameColor(kPanelBorder);
        context->setLineWidth(1.f);
        context->drawRect(r, kDrawStroked);

        // Header strip with the tool name and a Reset-to-sine button.
        context->setFont(fontLabel);
        context->setFontColor(gen_ == 0 ? kColorA : kColorB);
        context->drawString(gen_ == 0 ? "YARD 1" : "YARD 2",
                            CRect(r.left + 5, r.top + 2, rr.left - 2, r.top + 16), kLeftText);
        context->setFillColor(CColor(38, 46, 59));
        context->drawRect(rr, kDrawFilled);
        context->setFrameColor(kPanelBorder);
        context->setLineWidth(1.f);
        context->drawRect(rr, kDrawStroked);
        context->setFont(fontLabel);
        context->setFontColor(kText);
        context->drawString("Reset", rr, kCenterText);

        // One-cycle drawing area: grid + zero centerline.
        context->setFillColor(CColor(15, 20, 28));
        context->drawRect(tr, kDrawFilled);
        const CCoord midY = (tr.top + tr.bottom) * 0.5f;
        context->setFrameColor(CColor(34, 46, 60));
        context->setLineWidth(1.f);
        context->drawLine(CPoint(tr.left, midY), CPoint(tr.right, midY));
        context->drawLine(CPoint(tr.left, tr.top + tr.getHeight() * 0.25f),
                          CPoint(tr.right, tr.top + tr.getHeight() * 0.25f));
        context->drawLine(CPoint(tr.left, tr.top + tr.getHeight() * 0.75f),
                          CPoint(tr.right, tr.top + tr.getHeight() * 0.75f));
        for (int i = 1; i < 4; ++i) {
            const CCoord x = tr.left + tr.getWidth() * static_cast<float>(i) / 4.f;
            context->drawLine(CPoint(x, tr.top), CPoint(x, tr.bottom));
        }

        // The drawn single cycle, wrapped from sample 0 to the last sample.
        std::vector<std::pair<CCoord, CCoord>> pts;
        pts.reserve(kCustomCycleSize);
        const CCoord halfH = tr.getHeight() * 0.5f;
        for (int i = 0; i < kCustomCycleSize; ++i) {
            const CCoord x = tr.left + tr.getWidth() * static_cast<float>(i) /
                                         static_cast<float>(kCustomCycleSize - 1);
            const float s = std::clamp(cycle_[i], -1.f, 1.f);
            pts.emplace_back(x, midY - s * halfH);
        }
        strokePoly(context, pts, gen_ == 0 ? kColorA : kColorB, 1.5f);

        context->setFrameColor(CColor(47, 57, 72));
        context->setLineWidth(1.f);
        context->drawRect(tr, kDrawStroked);

        if (drawing_) {
            context->setFrameColor(gen_ == 0 ? kColorA : kColorB);
            context->setLineWidth(1.f);
            context->drawRect(r, kDrawStroked);
        }
    }

    void onMouseDownEvent(MouseDownEvent& event) override {
        if (event.buttonState.isLeft()) {
            if (resetRect().pointInside(event.mousePosition)) {
                resetToSine();
            } else {
                drawing_ = true;
                lastIndex_ = -1;
                paintAt(event.mousePosition);
            }
            event.consumed = true;
        } else if (event.buttonState.isRight()) {
            resetToSine();
            event.consumed = true;
        }
    }

    void onMouseMoveEvent(MouseMoveEvent& event) override {
        if (drawing_ && event.buttonState.has(MouseButton::Left)) {
            paintAt(event.mousePosition);
            event.consumed = true;
        }
    }

    void onMouseUpEvent(MouseUpEvent& event) override {
        if (drawing_) {
            drawing_ = false;
            lastIndex_ = -1;
            commit();
            event.consumed = true;
        }
    }

    void onMouseCancelEvent(MouseCancelEvent& event) override {
        if (drawing_) {
            drawing_ = false;
            lastIndex_ = -1;
            if (controller_) {
                cycle_ = controller_->customCycle(gen_);
                revision_ = controller_->customRevision(gen_);
            }
            invalid();
            event.consumed = true;
        }
    }

    void syncFromController() {
        if (!controller_ || drawing_) return;
        const uint32_t rev = controller_->customRevision(gen_);
        if (rev != revision_) {
            revision_ = rev;
            cycle_ = controller_->customCycle(gen_);
            invalid();
        }
    }

private:
    CRect traceRect() const {
        const CRect r = getViewSize();
        return CRect(r.left + 3, r.top + 18, r.right - 3, r.bottom - 3);
    }

    CRect resetRect() const {
        const CRect r = getViewSize();
        return CRect(r.right - 46, r.top + 2, r.right - 4, r.top + 16);
    }

    void paintAt(const CPoint& pos) {
        const CRect tr = traceRect();
        const CCoord x = std::clamp(pos.x, tr.left, tr.right);
        const CCoord y = std::clamp(pos.y, tr.top, tr.bottom);
        const float tx = static_cast<float>((x - tr.left) / std::max<CCoord>(1.0, tr.getWidth()));
        const int idx = std::clamp(static_cast<int>(std::lround(tx * (kCustomCycleSize - 1))),
                                   0, kCustomCycleSize - 1);
        const float amp = static_cast<float>(
            1.0 - 2.0 * ((y - tr.top) / std::max<CCoord>(1.0, tr.getHeight())));
        const float value = std::clamp(amp, -1.f, 1.f);

        if (lastIndex_ >= 0 && idx != lastIndex_) {
            const int a = std::min(lastIndex_, idx);
            const int b = std::max(lastIndex_, idx);
            const float va = lastIndex_ < idx ? lastValue_ : value;
            const float vb = lastIndex_ < idx ? value : lastValue_;
            for (int i = a; i <= b; ++i) {
                const float t = static_cast<float>(i - a) / static_cast<float>(b - a);
                cycle_[i] = va + (vb - va) * t;
            }
        } else {
            cycle_[idx] = value;
        }
        lastIndex_ = idx;
        lastValue_ = value;
        invalid();
    }

    void commit() {
        if (controller_) {
            controller_->updateCustomCycle(gen_, cycle_);
            revision_ = controller_->customRevision(gen_);
        }
        invalid();
    }

    void resetToSine() {
        drawing_ = false;
        lastIndex_ = -1;
        if (controller_) {
            controller_->resetCustomCycle(gen_);
            cycle_ = controller_->customCycle(gen_);
            revision_ = controller_->customRevision(gen_);
        } else {
            cycle_ = defaultCustomCycle();
        }
        invalid();
    }

    YarrrGnomeController* controller_;
    int gen_;
    CustomCycle cycle_{};
    uint32_t revision_ = 0;
    bool drawing_ = false;
    int lastIndex_ = -1;
    float lastValue_ = 0.f;
};

class Fader : public CControl {
public:
    enum class Orientation { kVertical, kHorizontal };

    Fader(const CRect& size, EditController* controller, ParamID id,
          const std::string& label, CColor accent,
          Orientation orientation = Orientation::kVertical, bool inverted = false)
    : CControl(size, nullptr, static_cast<int32_t>(id))
    , controller_(controller)
    , id_(id)
    , label_(label)
    , accent_(accent)
    , orientation_(orientation)
    , inverted_(inverted) {
        setMin(0.f);
        setMax(1.f);
        setDefaultValue(static_cast<float>(plainToNormalized(id, paramInfo(id).defaultPlain)));
        setValue(getDefaultValue());
    }

    CLASS_METHODS_NOCOPY(Fader, CControl)

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        context->setFillColor(kPanel);
        context->drawRect(r, kDrawFilled);
        if (orientation_ == Orientation::kHorizontal) {
            drawHorizontal(context, r);
        } else {
            drawVertical(context, r);
        }
        if (isEditing()) {
            context->setFrameColor(accent_);
            context->setLineWidth(1.f);
            context->drawRect(r, kDrawStroked);
        }
    }

    void onMouseDownEvent(MouseDownEvent& event) override {
        if (event.buttonState.isLeft()) {
            if (!isEditing()) beginEdit();
            dragStartValue_ = getValue();
            if (orientation_ == Orientation::kHorizontal) setFromX(event.mousePosition.x);
            else setFromY(event.mousePosition.y);
            event.consumed = true;
        } else if (event.buttonState.isRight()) {
            resetToDefault();
            event.consumed = true;
        }
    }

    void onMouseMoveEvent(MouseMoveEvent& event) override {
        if (isEditing() && event.buttonState.has(MouseButton::Left)) {
            if (orientation_ == Orientation::kHorizontal) setFromX(event.mousePosition.x);
            else setFromY(event.mousePosition.y);
            event.consumed = true;
        }
    }

    void onMouseUpEvent(MouseUpEvent& event) override {
        if (isEditing()) {
            endEdit();
            event.consumed = true;
        }
    }

    void onMouseCancelEvent(MouseCancelEvent& event) override {
        if (isEditing()) {
            setValue(dragStartValue_);
            valueChanged();
            endEdit();
            event.consumed = true;
        }
    }

    void onMouseWheelEvent(MouseWheelEvent& event) override {
        float newValue = std::clamp(getValue() + static_cast<float>(event.deltaY) * 0.02f, 0.f, 1.f);
        if (!isEditing()) beginEdit();
        setValue(newValue);
        valueChanged();
        if (!isEditing()) endEdit();
        invalid();
        event.consumed = true;
    }

    void beginEdit() override {
        CControl::beginEdit();
        if (controller_) controller_->beginEdit(id_);
    }

    void endEdit() override {
        if (controller_) controller_->endEdit(id_);
        CControl::endEdit();
    }

    void valueChanged() override {
        if (controller_) {
            controller_->setParamNormalized(id_, getValue());
            controller_->performEdit(id_, getValue());
        }
    }

    void syncFromController() {
        if (!controller_ || isEditing()) return;
        float norm = static_cast<float>(controller_->getParamNormalized(id_));
        if (std::abs(norm - getValue()) > 1e-5f) {
            setValue(norm);
            setDirty(true);
        }
    }

private:
    void drawVertical(CDrawContext* context, const CRect& r) {
        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString(label_.c_str(), CRect(r.left, r.top + 1, r.right, r.top + 15), kCenterText);

        const CRect tr = trackRect();
        context->setFillColor(CColor(38, 46, 59));
        context->drawRect(tr, kDrawFilled);
        context->setFrameColor(kTrack);
        context->setLineWidth(1.f);
        context->drawRect(tr, kDrawStroked);

        for (int i = 0; i <= 4; ++i) {
            const CCoord y = tr.bottom - tr.getHeight() * static_cast<float>(i) / 4.f;
            context->setFrameColor(CColor(48, 58, 74));
            context->setLineWidth(1.f);
            context->drawLine(CPoint(tr.right + 3, y), CPoint(tr.right + 9, y));
        }

        const float t = std::clamp(getValue(), 0.f, 1.f);
        const CCoord handleY = tr.bottom - tr.getHeight() * t;
        if (t > 0.001f) {
            context->setFillColor(CColor(accent_.red, accent_.green, accent_.blue, 150));
            context->drawRect(CRect(tr.left + 1, handleY, tr.right - 1, tr.bottom - 1), kDrawFilled);
        }
        CRect handle(tr.left - 10, handleY - 5, tr.right + 10, handleY + 5);
        context->setFillColor(kText);
        context->drawRect(handle, kDrawFilled);
        context->setFrameColor(accent_);
        context->setLineWidth(1.5f);
        context->drawRect(handle, kDrawStroked);

        const double plain = normalizedToPlain(id_, static_cast<double>(t));
        const std::string valueText = formatParamValue(id_, plain);
        context->setFont(fontValue);
        context->setFontColor(kText);
        context->drawString(valueText.c_str(), CRect(r.left, r.bottom - 15, r.right, r.bottom - 1), kCenterText);
    }

    // Horizontal strip fader: value readout above, end labels at the track
    // ends ("1" left, "2" right), accent fill from the center to the handle.
    void drawHorizontal(CDrawContext* context, const CRect& r) {
        const CRect tr = trackRect();
        const float t = std::clamp(getValue(), 0.f, 1.f);

        const double plain = normalizedToPlain(id_, static_cast<double>(t));
        context->setFont(fontValue);
        context->setFontColor(kText);
        context->drawString(formatParamValue(id_, plain).c_str(),
                            CRect(r.left, r.top, r.right, r.top + 12), kCenterText);

        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString("1", CRect(r.left, tr.top - 4, tr.left - 2, tr.bottom + 4), kRightText);
        context->drawString("2", CRect(tr.right + 2, tr.top - 4, r.right, tr.bottom + 4), kLeftText);

        context->setFillColor(CColor(38, 46, 59));
        context->drawRect(tr, kDrawFilled);
        context->setFrameColor(kTrack);
        context->setLineWidth(1.f);
        context->drawRect(tr, kDrawStroked);

        const CCoord hx = handleX();
        const CCoord cx = (tr.left + tr.right) * 0.5f;
        if (std::abs(hx - cx) > 0.5f) {
            context->setFillColor(CColor(accent_.red, accent_.green, accent_.blue, 150));
            context->drawRect(CRect(std::min(hx, cx), tr.top + 1, std::max(hx, cx), tr.bottom - 1),
                              kDrawFilled);
        }
        context->setFrameColor(CColor(64, 78, 96));
        context->setLineWidth(1.f);
        context->drawLine(CPoint(cx, tr.top - 2), CPoint(cx, tr.bottom + 2));

        drawHamster(context, hx, (tr.top + tr.bottom) * 0.5f);
    }

    // Tiny hamster that rides the horizontal fader track as its handle.
    static void drawHamster(CDrawContext* context, CCoord cx, CCoord cy) {
        // Body and head.
        context->setFillColor(CColor(196, 150, 96));
        context->drawEllipse(CRect(cx - 8, cy - 4, cx + 8, cy + 6), kDrawFilled);
        context->setFillColor(CColor(218, 172, 112));
        context->drawEllipse(CRect(cx - 6, cy - 8, cx + 6, cy + 4), kDrawFilled);
        // Ears (with pink inner ear).
        context->setFillColor(CColor(218, 172, 112));
        context->drawEllipse(CRect(cx - 7, cy - 11, cx - 2, cy - 6), kDrawFilled);
        context->drawEllipse(CRect(cx + 2, cy - 11, cx + 7, cy - 6), kDrawFilled);
        context->setFillColor(CColor(232, 150, 150));
        context->drawEllipse(CRect(cx - 6, cy - 10, cx - 3, cy - 7), kDrawFilled);
        context->drawEllipse(CRect(cx + 3, cy - 10, cx + 6, cy - 7), kDrawFilled);
        // Eyes and nose.
        context->setFillColor(CColor(30, 24, 20));
        context->drawEllipse(CRect(cx - 4, cy - 5, cx - 2, cy - 3), kDrawFilled);
        context->drawEllipse(CRect(cx + 2, cy - 5, cx + 4, cy - 3), kDrawFilled);
        context->setFillColor(CColor(232, 130, 130));
        context->drawEllipse(CRect(cx - 1, cy - 2, cx + 1, cy), kDrawFilled);
        // Feet.
        context->setFillColor(CColor(170, 124, 78));
        context->drawEllipse(CRect(cx - 6, cy + 4, cx - 1, cy + 7), kDrawFilled);
        context->drawEllipse(CRect(cx + 1, cy + 4, cx + 6, cy + 7), kDrawFilled);
    }

    CRect trackRect() const {
        const CRect r = getViewSize();
        if (orientation_ == Orientation::kHorizontal) {
            return CRect(r.left + 16.f, r.top + 18.f, r.right - 16.f, r.top + 30.f);
        }
        const CCoord cx = (r.left + r.right) * 0.5f;
        return CRect(cx - 5.f, r.top + 18.f, cx + 5.f, r.bottom - 18.f);
    }

    CCoord handleX() const {
        const CRect tr = trackRect();
        const float t = std::clamp(getValue(), 0.f, 1.f);
        return inverted_ ? tr.right - tr.getWidth() * t : tr.left + tr.getWidth() * t;
    }

    void setFromY(CCoord y) {
        const CRect tr = trackRect();
        const float t = std::clamp(static_cast<float>((tr.bottom - y) / tr.getHeight()), 0.f, 1.f);
        setValue(t);
        valueChanged();
        invalid();
    }

    void setFromX(CCoord x) {
        const CRect tr = trackRect();
        float t = static_cast<float>((x - tr.left) / tr.getWidth());
        if (inverted_) t = 1.f - t;
        setValue(std::clamp(t, 0.f, 1.f));
        valueChanged();
        invalid();
    }

    void resetToDefault() {
        if (!isEditing()) beginEdit();
        setValue(getDefaultValue());
        valueChanged();
        if (isEditing()) endEdit();
        invalid();
    }

    EditController* controller_;
    ParamID id_;
    std::string label_;
    CColor accent_;
    Orientation orientation_;
    bool inverted_;
    float dragStartValue_ = 0.f;
};

class VuMeter : public CView {
public:
    explicit VuMeter(const CRect& size) : CView(size) {
        setMouseEnabled(false);
    }

    CLASS_METHODS_NOCOPY(VuMeter, CView)

    void update(float leftPeak, float rightPeak) {
        auto step = [](float peak, float& level, float& hold, int& holdTicks) {
            peak = std::clamp(peak, 0.f, 1.f);
            level = std::max(peak, level * 0.80f);
            if (level < 0.0005f) level = 0.f;
            if (peak >= hold) {
                hold = peak;
                holdTicks = 14;
            } else if (holdTicks > 0) {
                --holdTicks;
            } else {
                hold *= 0.90f;
                if (hold < 0.0005f) hold = 0.f;
            }
        };
        step(leftPeak, levelL_, holdL_, holdTicksL_);
        step(rightPeak, levelR_, holdR_, holdTicksR_);
        invalid();
    }

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        context->setFillColor(kPanel);
        context->drawRect(r, kDrawFilled);
        context->setFrameColor(kPanelBorder);
        context->setLineWidth(1.f);
        context->drawRect(r, kDrawStroked);

        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString("LEVEL", CRect(r.left, r.top + 1, r.right, r.top + 15), kCenterText);

        auto toNorm = [](float amp) {
            if (amp <= 1e-5f) return 0.f;
            const float db = 20.f * std::log10(amp);
            return std::clamp((db + 60.f) / 60.f, 0.f, 1.f);
        };

        const CCoord top = r.top + 18.f;
        const CCoord bottom = r.bottom - 16.f;
        const CCoord height = bottom - top;
        const CCoord barW = 12.f;
        const CCoord gap = 8.f;
        const CCoord totalW = barW * 2.f + gap;
        const CCoord x0 = r.left + 8.f;

        const float levels[2] = {levelL_, levelR_};
        const float holds[2] = {holdL_, holdR_};
        for (int i = 0; i < 2; ++i) {
            CRect bar(x0 + i * (barW + gap), top, x0 + i * (barW + gap) + barW, bottom);
            context->setFillColor(CColor(14, 19, 26));
            context->drawRect(bar, kDrawFilled);
            const float n = toNorm(levels[i]);
            if (n > 0.001f) {
                const CCoord y = bottom - height * n;
                const CColor fill = n > 0.88f ? CColor(255, 96, 96)
                                              : (n > 0.72f ? CColor(255, 200, 84) : kAccent);
                context->setFillColor(fill);
                context->drawRect(CRect(bar.left + 1, y, bar.right - 1, bar.bottom - 1), kDrawFilled);
            }
            const float hn = toNorm(holds[i]);
            if (hn > 0.001f) {
                const CCoord hy = bottom - height * hn;
                context->setFrameColor(kText);
                context->setLineWidth(2.f);
                context->drawLine(CPoint(bar.left, hy), CPoint(bar.right, hy));
            }
        }

        // dB scale ticks and labels on the right edge.
        const CCoord barRight = x0 + totalW;
        static const int marks[] = {0, -12, -24, -48};
        for (int db : marks) {
            const float n = static_cast<float>(db + 60) / 60.f;
            const CCoord y = bottom - height * n;
            context->setFrameColor(CColor(64, 78, 96));
            context->setLineWidth(1.f);
            context->drawLine(CPoint(barRight + 1, y), CPoint(barRight + 4, y));
            char label[8];
            std::snprintf(label, sizeof(label), "%d", db);
            context->setFont(fontLabel);
            context->setFontColor(kDimText);
            context->drawString(label, CRect(barRight + 4, y - 6, r.right - 3, y + 6), kRightText);
        }

        context->setFont(fontValue);
        context->setFontColor(kText);
        context->drawString("L", CRect(x0, r.bottom - 14, x0 + barW, r.bottom), kCenterText);
        context->drawString("R", CRect(x0 + barW + gap, r.bottom - 14, x0 + totalW, r.bottom), kCenterText);
    }

private:
    float levelL_ = 0.f;
    float levelR_ = 0.f;
    float holdL_ = 0.f;
    float holdR_ = 0.f;
    int holdTicksL_ = 0;
    int holdTicksR_ = 0;
};

class OutputScope : public CView {
public:
    OutputScope(const CRect& size, YarrrGnomeController* controller)
    : CView(size)
    , controller_(controller) {
        setMouseEnabled(false);
        window_.fill(0.f);
    }

    CLASS_METHODS_NOCOPY(OutputScope, CView)

    void pull() {
        if (!controller_) return;
        const uint32_t end = controller_->scopeWritePos();
        if (end == lastWritePos_) return;
        lastWritePos_ = end;
        controller_->copyScopeRange(end, window_.data(), static_cast<int>(window_.size()));
        hasData_ = true;
        invalid();
    }

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        context->setFillColor(CColor(12, 16, 22));
        context->drawRect(r, kDrawFilled);
        context->setFrameColor(kPanelBorder);
        context->setLineWidth(1.f);
        context->drawRect(r, kDrawStroked);

        const CCoord left = r.left + 3;
        const CCoord right = r.right - 3;
        const CCoord top = r.top + 15;
        const CCoord bottom = r.bottom - 3;
        const CCoord midY = (top + bottom) * 0.5f;
        const CCoord amp = (bottom - top) * 0.46f;

        context->setFrameColor(CColor(34, 46, 60));
        context->setLineWidth(1.f);
        context->drawLine(CPoint(left, midY), CPoint(right, midY));
        for (int i = 1; i < 4; ++i) {
            const CCoord x = left + (right - left) * static_cast<float>(i) / 4.f;
            context->drawLine(CPoint(x, top), CPoint(x, bottom));
        }

        // Trigger on a rising zero crossing so the trace stays horizontally stable.
        int start = 0;
        for (int i = 1; i < static_cast<int>(window_.size()); ++i) {
            if (window_[i - 1] <= 0.f && window_[i] > 0.f) {
                start = i - 1;
                break;
            }
        }
        const int count = static_cast<int>(window_.size()) - start;
        if (hasData_ && count > 1) {
            std::vector<std::pair<CCoord, CCoord>> pts;
            pts.reserve(static_cast<size_t>(count));
            for (int i = 0; i < count; ++i) {
                const float x = static_cast<float>(i) / static_cast<float>(count - 1);
                const float sample = std::clamp(window_[start + i], -1.f, 1.f);
                pts.emplace_back(left + (right - left) * x, midY - sample * amp);
            }
            strokePoly(context, pts, kAccent, 1.5f);
        }

        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString("SCOPE", CRect(r.left + 5, r.top + 2, r.right - 4, r.top + 14), kLeftText);
    }

private:
    YarrrGnomeController* controller_;
    std::array<float, yarrrgnome::kScopeSamples> window_{};
    uint32_t lastWritePos_ = 0;
    bool hasData_ = false;
};

// Small oscilloscope for one waveform generator's output stage (post-blank,
// post-amp generator signal, pre-balance/filter/master), shown in the header.
class GeneratorScope : public CView {
public:
    GeneratorScope(const CRect& size, YarrrGnomeController* controller, int gen,
                   const std::string& label, CColor color)
    : CView(size)
    , controller_(controller)
    , gen_(std::clamp(gen, 0, 1))
    , label_(label)
    , color_(color) {
        setMouseEnabled(false);
        window_.fill(0.f);
    }

    CLASS_METHODS_NOCOPY(GeneratorScope, CView)

    void pull() {
        if (!controller_) return;
        const uint32_t end = controller_->genScopeWritePos(gen_);
        if (end == lastWritePos_) return;
        lastWritePos_ = end;
        controller_->copyGenScopeRange(gen_, end, window_.data(), static_cast<int>(window_.size()));
        hasData_ = true;
        invalid();
    }

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        context->setFillColor(CColor(12, 16, 22));
        context->drawRect(r, kDrawFilled);
        context->setFrameColor(kPanelBorder);
        context->setLineWidth(1.f);
        context->drawRect(r, kDrawStroked);

        const bool showLabel = !label_.empty();
        const CCoord left = r.left + 3;
        const CCoord right = r.right - 3;
        const CCoord top = r.top + (showLabel ? 13 : 3);
        const CCoord bottom = r.bottom - 3;
        const CCoord midY = (top + bottom) * 0.5f;
        const CCoord amp = (bottom - top) * 0.46f;

        context->setFrameColor(CColor(32, 42, 54));
        context->setLineWidth(1.f);
        context->drawLine(CPoint(left, midY), CPoint(right, midY));
        for (int i = 1; i < 4; ++i) {
            const CCoord x = left + (right - left) * static_cast<float>(i) / 4.f;
            context->drawLine(CPoint(x, top), CPoint(x, bottom));
        }

        // Trigger on a rising zero crossing so the trace stays horizontally stable.
        int start = 0;
        for (int i = 1; i < static_cast<int>(window_.size()); ++i) {
            if (window_[i - 1] <= 0.f && window_[i] > 0.f) {
                start = i - 1;
                break;
            }
        }
        const int count = static_cast<int>(window_.size()) - start;
        if (hasData_ && count > 1) {
            std::vector<std::pair<CCoord, CCoord>> pts;
            pts.reserve(static_cast<size_t>(count));
            for (int i = 0; i < count; ++i) {
                const float x = static_cast<float>(i) / static_cast<float>(count - 1);
                const float sample = std::clamp(window_[start + i], -1.f, 1.f);
                pts.emplace_back(left + (right - left) * x, midY - sample * amp);
            }
            strokePoly(context, pts, color_, 1.5f);
        }

        if (showLabel) {
            context->setFont(fontLabel);
            context->setFontColor(color_);
            context->drawString(label_.c_str(), CRect(r.left + 5, r.top, r.right - 4, r.top + 13),
                                kLeftText);
        }
    }

private:
    YarrrGnomeController* controller_;
    int gen_;
    std::string label_;
    CColor color_;
    std::array<float, yarrrgnome::kScopeSamples> window_{};
    uint32_t lastWritePos_ = 0;
    bool hasData_ = false;
};

class GnomeView : public CView {
public:
    explicit GnomeView(const CRect& size) : CView(size) {
        setMouseEnabled(false);
    }

    CLASS_METHODS_NOCOPY(GnomeView, CView)

    // Anger is the louder of the final output (post-master, post-shaper peak,
    // mapped over -36..0 dBFS) and the RAGE drive knob, so cranking RAGE always
    // makes the gnome blow up even in quiet passages. `balance` (0 = Yard 2,
    // 1 = Yard 1) steers which side the axe swings at.
    void setOutputLevel(float peak, float rageKnob, float balance) {
        balance_ = std::clamp(balance, 0.f, 1.f);
        const float db = peak > 1e-5f ? 20.f * std::log10(peak) : -96.f;
        const float loud = std::clamp((db + 36.f) / 36.f, 0.f, 1.f);
        const float target = std::max(loud, std::clamp(rageKnob, 0.f, 1.f));
        const float previous = level_;
        level_ = std::max(target, level_ * 0.86f);
        if (level_ < 0.001f) level_ = 0.f;
        if (level_ > 0.001f) {
            phase_ += 0.05f + 0.25f * level_;
            if (phase_ > 1000.f) phase_ -= 1000.f;
        }
        const float hop = std::max(0.f, std::sin(phase_ * 2.f * kPi));
        bob_ = hop * 7.5f * level_;
        if (level_ > 0.001f || std::abs(level_ - previous) > 0.002f) invalid();
    }

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        // Fill the view: the figure is as large as the smaller dimension allows.
        const float scale = std::min(r.getWidth() / 64.f, (r.getHeight() - 4.f) / 44.f);
        const CCoord figW = 64.f * scale;
        const CCoord figH = 44.f * scale;
        const CCoord left = r.left + (r.getWidth() - figW) * 0.5f;
        const CCoord baseTop = r.top + (r.getHeight() - figH) * 0.5f;

        const float g = std::clamp(level_, 0.f, 1.f);
        // Explosion ramps in from 45% anger; the axe comes out from 70% and is
        // fully drawn at 90%.
        const float rage = std::clamp((g - 0.45f) / 0.35f, 0.f, 1.f);
        const float axeMix = std::clamp((g - 0.7f) / 0.2f, 0.f, 1.f);

        // The gnome shakes harder the more it explodes, and stops hopping once
        // it is busy smashing.
        const CCoord shakeX = std::sin(phase_ * 37.f) * rage * 1.8f * scale;
        const CCoord shakeY = std::cos(phase_ * 43.f) * rage * 1.8f * scale;
        const CCoord hop = bob_ * (1.f - 0.7f * axeMix) * (scale / 0.76f);
        const CCoord figTop = baseTop - hop + shakeY;
        drawGnomeFigure(context, left + shakeX, figTop, scale, g, kHatRed, true);

        // Explosion: radial sparks bursting out around the gnome.
        if (rage > 0.02f) {
            const CCoord cx = left + figW * 0.5f;
            const CCoord cy = figTop + figH * 0.45f;
            for (int i = 0; i < 12; ++i) {
                const float a = static_cast<float>(i) * (2.f * kPi / 12.f) + phase_ * 0.09f;
                const float jitter = 0.6f + 0.4f * std::sin(phase_ * 1.7f + static_cast<float>(i) * 2.3f);
                const CCoord inner = (14.f + 6.f * jitter) * rage * scale;
                const CCoord outer = inner + (4.f + 7.f * jitter) * rage * scale;
                context->setFrameColor(CColor(255, 120, 60,
                    static_cast<uint8_t>(std::clamp(200.f * rage, 0.f, 200.f))));
                context->setLineWidth(std::max(1.5f, 2.f * scale));
                context->drawLine(CPoint(cx + std::cos(a) * inner, cy + std::sin(a) * inner),
                                  CPoint(cx + std::cos(a) * outer, cy + std::sin(a) * outer));
            }
        }

        if (axeMix > 0.01f) drawAxeAndBricks(context, r, left, figTop, axeMix, scale);
    }

private:
    // At maximum output the gnome pulls out an axe and smashes a brick pile at
    // its feet. The pile slides from the left (Balance = Yard 1) to the right
    // (Balance = Yard 2), and the swing mirrors to follow it.
    void drawAxeAndBricks(CDrawContext* context, const CRect& r, CCoord figLeft,
                          CCoord figTop, float mix, float scale) {
        auto X = [&](float x) { return figLeft + x * scale; };
        auto Y = [&](float y) { return figTop + y * scale; };

        const float swing = std::sin(phase_ * 0.6f);       // -1 raised .. +1 down
        const float impact = std::clamp((swing - 0.35f) / 0.65f, 0.f, 1.f);
        const uint8_t alpha = static_cast<uint8_t>(
            std::clamp(255.f * mix, 0.f, 255.f));

        // 1 = Yard 1 (strike left), 0 = Yard 2 (strike right), 0.5 = straight down.
        const float t = balance_;

        // Brick pile at the gnome's feet, sliding with the balance.
        const CCoord brickW = 8.f * scale;
        const CCoord brickH = 4.f * scale;
        const CCoord pileW = brickW * 2.f;
        const CCoord bx = r.left + 2.f + (r.getWidth() - 4.f - pileW) * (1.f - t);
        const CCoord by = Y(44);
        auto drawBrick = [&](CCoord x, CCoord y, bool cracked) {
            context->setFillColor(CColor(150, 78, 52, alpha));
            context->drawRect(CRect(x, y - brickH, x + brickW, y), kDrawFilled);
            context->setFrameColor(CColor(96, 48, 32, alpha));
            context->setLineWidth(1.f);
            context->drawRect(CRect(x, y - brickH, x + brickW, y), kDrawStroked);
            if (cracked) {
                context->setFrameColor(CColor(20, 16, 14, alpha));
                context->drawLine(CPoint(x + 2 * scale, y - brickH), CPoint(x + 4 * scale, y - 1 * scale));
                context->drawLine(CPoint(x + 4 * scale, y - 1 * scale), CPoint(x + 1 * scale, y));
                context->drawLine(CPoint(x + 6 * scale, y - brickH), CPoint(x + 7 * scale, y - 1.5f * scale));
            }
        };
        drawBrick(bx, by, false);
        drawBrick(bx + brickW, by, false);
        drawBrick(bx + (pileW - brickW) * 0.5f, by - brickH, impact > 0.4f);

        // Chips flying off the top brick on impact, away from the gnome's center.
        if (impact > 0.4f) {
            const float dir = (bx + pileW * 0.5f) < (r.left + r.right) * 0.5f ? -1.f : 1.f;
            context->setFillColor(CColor(190, 110, 74, alpha));
            for (int i = 0; i < 4; ++i) {
                const CCoord dx = impact * static_cast<CCoord>(4 + i * 3) * scale;
                const CCoord dy = impact * static_cast<CCoord>(5 + i * 3) * scale;
                const CCoord cx = bx + (4.5f + static_cast<float>(i) * 3.5f) * scale + dir * dx;
                const CCoord cy = by - (10.f + static_cast<float>(i) * 2.5f) * scale - dy;
                context->drawRect(CRect(cx, cy, cx + 2.2f * scale, cy + 2.2f * scale), kDrawFilled);
            }
        }

        // Axe swung from the hand on the side being struck: raised on that side,
        // then down onto the pile. Angles: 0 = right, 90 = down, 180 = left,
        // 270 = up. Full length as soon as it appears; the fade-in is done with
        // alpha.
        const CCoord px = X(26.f + 12.f * (1.f - t));
        const CCoord py = Y(33);
        const float strikeDeg = 10.f + 160.f * t;
        const float raisedDeg = strikeDeg + 60.f * (2.f * t - 1.f);
        const float angleDeg = raisedDeg + (strikeDeg - raisedDeg) * (0.5f + 0.5f * swing);
        const float a = angleDeg * kPi / 180.f;
        const CCoord len = 24.f * scale;
        const CCoord ex = px + std::cos(a) * len;
        const CCoord ey = py + std::sin(a) * len;
        context->setFrameColor(CColor(120, 82, 46, alpha));
        context->setLineWidth(std::max(2.f, 2.5f * scale));
        context->drawLine(CPoint(px, py), CPoint(ex, ey));
        const CCoord hx = std::cos(a + kPi * 0.5f) * 4.f * scale;
        const CCoord hy = std::sin(a + kPi * 0.5f) * 4.f * scale;
        const CCoord pad = 1.5f * scale;
        context->setFillColor(CColor(190, 200, 210, alpha));
        context->drawRect(CRect(ex - hx - pad, ey - hy - pad, ex + hx + pad, ey + hy + pad), kDrawFilled);
        context->setFrameColor(CColor(120, 130, 140, alpha));
        context->setLineWidth(1.f);
        context->drawRect(CRect(ex - hx - pad, ey - hy - pad, ex + hx + pad, ey + hy + pad), kDrawStroked);
    }

    float level_ = 0.f;
    float phase_ = 0.f;
    float bob_ = 0.f;
    float balance_ = 0.5f;
};

// Group of gnomes in the header that hop left-to-right in proportion to one
// generator's output peak (Yard 1 = red hats, Yard 2 = blue hats). The level is
// derived from that generator's output scope ring, so each group mirrors the
// waveform it sits above.
class JumpGnomeGroup : public CView {
public:
    JumpGnomeGroup(const CRect& size, YarrrGnomeController* controller, int gen, CColor hat)
    : CView(size)
    , controller_(controller)
    , gen_(std::clamp(gen, 0, 1))
    , hat_(hat) {
        setMouseEnabled(false);
        window_.fill(0.f);
    }

    CLASS_METHODS_NOCOPY(JumpGnomeGroup, CView)

    void tick() {
        float peak = 0.f;
        if (controller_) {
            const uint32_t end = controller_->genScopeWritePos(gen_);
            if (end != lastWritePos_) {
                lastWritePos_ = end;
                controller_->copyGenScopeRange(gen_, end, window_.data(),
                                               static_cast<int>(window_.size()));
                for (float s : window_) peak = std::max(peak, std::abs(s));
            }
        }
        const float db = peak > 1e-5f ? 20.f * std::log10(peak) : -96.f;
        const float target = std::clamp((db + 48.f) / 48.f, 0.f, 1.f);
        const float previous = level_;
        level_ = std::max(target, level_ * 0.88f);
        if (level_ < 0.001f) level_ = 0.f;
        if (level_ > 0.001f) {
            phase_ += 0.05f + 0.25f * level_;
            if (phase_ > 1000.f) phase_ -= 1000.f;
        }
        if (level_ > 0.001f || std::abs(level_ - previous) > 0.002f) invalid();
    }

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        constexpr int kNumGnomes = 8;
        constexpr float scale = 0.5f;
        const CCoord cellW = r.getWidth() / static_cast<CCoord>(kNumGnomes);
        const CCoord figW = 64.f * scale;
        const CCoord figH = 44.f * scale;
        const CCoord baseTop = r.bottom - 2.f - figH;
        const CCoord maxLift = std::max<CCoord>(0.f, baseTop - r.top - 1.f);
        const float g = std::clamp(level_, 0.f, 1.f);
        // Louder output carries the hopping wave further from left to right.
        const float reach = 0.12f + 0.88f * g;
        for (int i = 0; i < kNumGnomes; ++i) {
            const float pos = (static_cast<float>(i) + 0.5f) / static_cast<float>(kNumGnomes);
            float hop = 0.f;
            if (pos <= reach && g > 0.01f) {
                float ph = phase_ - static_cast<float>(i) * 0.12f;
                ph -= std::floor(ph);
                hop = std::max(0.f, std::sin(ph * 2.f * kPi));
            }
            const CCoord lift = maxLift * static_cast<CCoord>(hop * g);
            const CCoord cx = r.left + cellW * (static_cast<CCoord>(i) + 0.5f);
            drawGnomeFigure(context, cx - figW * 0.5f, baseTop - lift, scale, g, hat_);
        }
    }

private:
    YarrrGnomeController* controller_;
    int gen_;
    CColor hat_;
    std::array<float, yarrrgnome::kScopeSamples> window_{};
    uint32_t lastWritePos_ = 0;
    float level_ = 0.f;
    float phase_ = 0.f;
};

class BackgroundView : public CView {
public:
    BackgroundView(const CRect& size) : CView(size) {
        setMouseEnabled(false);
    }

    CLASS_METHODS_NOCOPY(BackgroundView, CView)

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        context->setFillColor(kBackground);
        context->drawRect(r, kDrawFilled);

        const CRect panels[] = {
            {16, 102, 380, 416},     // Yard 1
            {388, 102, 612, 416},    // Oscillator / Mix (untitled: the gnome fills it)
            {620, 102, 984, 416},    // Yard 2
            {16, 422, 380, 586},     // LFO 1
            {388, 470, 612, 586},    // Amp Envelope
            {620, 422, 984, 586},    // LFO 2
            {16, 592, 612, 754},     // Cat (filter)
            {620, 592, 984, 754},    // Output
            {388, 422, 612, 466}     // Randomize buttons pane
        };
        const char* titles[] = {
            "YARD 1", "", "YARD 2",
            "LFO 1", "AMP ENVELOPE", "LFO 2",
            "CAT", "OUTPUT", ""
        };
        for (int i = 0; i < 9; ++i) {
            context->setFillColor(kPanel);
            context->drawRect(panels[i], kDrawFilled);
            context->setFrameColor(kPanelBorder);
            context->setLineWidth(1.f);
            context->drawRect(panels[i], kDrawStroked);
            if (titles[i][0] == '\0') continue;
            context->setFont(fontSection);
            context->setFontColor(i < 3 ? kAccent : kText);
            context->drawString(titles[i],
                                CRect(panels[i].left + 10, panels[i].top + 5,
                                      panels[i].right - 10, panels[i].top + 23),
                                kLeftText);
        }

        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString("START", CRect(24, 212, 62, 234), kLeftText);
        context->drawString("START", CRect(628, 212, 666, 234), kLeftText);
        context->drawString("END", CRect(24, 240, 62, 262), kLeftText);
        context->drawString("END", CRect(628, 240, 666, 262), kLeftText);
        context->drawString("SHAPE", CRect(24, 458, 82, 480), kLeftText);
        context->drawString("SHAPE", CRect(628, 458, 686, 480), kLeftText);

        // Explicit LFO routing legends: destinations are defined in the LFO
        // panels so the six depth knobs are self-explanatory.
        static const char* const kRouteLine1 =
            "ROUTES -> Pitch: osc pitch | Filter: cutoff | Amp: level";
        static const char* const kRouteLine2 =
            "Morph 1/2: gen morph | Balance: 1/2 mix | Mod Wheel: depth";
        for (int lfo = 0; lfo < 2; ++lfo) {
            const CRect& p = panels[3 + lfo * 2];
            context->drawString(kRouteLine1, CRect(p.left + 62, 426, p.right - 8, 440), kLeftText);
            context->drawString(kRouteLine2, CRect(p.left + 8, 440, p.right - 8, 454), kLeftText);
        }

        // Footer strip: build/version credit line.
        context->setFrameColor(kPanelBorder);
        context->setLineWidth(1.f);
        context->drawLine(CPoint(16, 754), CPoint(kEditorWidth - 16, 754));
        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString("YARRR GNOME alpha 0.1 by Rylan White - allhousemusic.com",
                            CRect(0, 756, kEditorWidth, 770), kCenterText);
    }
};

} // namespace duieditor

using namespace duieditor;

YarrrGnomeEditor::YarrrGnomeEditor(void* controller)
: VSTGUIEditor(controller, new ViewRect(0, 0, kEditorWidth, kEditorHeight))
, typedController_(static_cast<YarrrGnomeController*>(controller)) {
    setIdleRate(50);
}

YarrrGnomeEditor::~YarrrGnomeEditor() {
    knobs_.clear();
    shapeButtons_.clear();
    toggleButtons_.clear();
    pencilEditors_.clear();
    masterFader_ = nullptr;
    balanceFader_ = nullptr;
    vuMeter_ = nullptr;
    scope_ = nullptr;
    outputScope_ = nullptr;
    genScopes_[0] = nullptr;
    genScopes_[1] = nullptr;
    gnome_ = nullptr;
    gnomeGroups_[0] = nullptr;
    gnomeGroups_[1] = nullptr;
}

bool PLUGIN_API YarrrGnomeEditor::open(void* parent, const PlatformType& platformType) {
    frame = new CFrame(CRect(0, 0, kEditorWidth, kEditorHeight), this);
    buildUI();
    frame->open(parent, platformType);
    return true;
}

void PLUGIN_API YarrrGnomeEditor::close() {
    knobs_.clear();
    shapeButtons_.clear();
    toggleButtons_.clear();
    pencilEditors_.clear();
    masterFader_ = nullptr;
    balanceFader_ = nullptr;
    vuMeter_ = nullptr;
    scope_ = nullptr;
    outputScope_ = nullptr;
    genScopes_[0] = nullptr;
    genScopes_[1] = nullptr;
    gnome_ = nullptr;
    gnomeGroups_[0] = nullptr;
    gnomeGroups_[1] = nullptr;
    if (frame) {
        frame->forget();
        frame = nullptr;
    }
}

CMessageResult YarrrGnomeEditor::notify(CBaseObject* sender, const char* message) {
    if (message == CVSTGUITimer::kMsgTimer) {
        if (frame) {
            frame->idle();
            refreshControls();
        }
        return kMessageNotified;
    }
    return VSTGUIEditor::notify(sender, message);
}

void YarrrGnomeEditor::buildUI() {
    if (!frame) return;
    frame->addView(new BackgroundView(CRect(0, 0, kEditorWidth, kEditorHeight)));

    scope_ = new WaveScope(CRect(16, 8, 984, 96), controller, &currentParams_);
    frame->addView(scope_);

    auto addKnob = [&](const CRect& rect, ParamID id, const char* label, CColor accent = kAccent) {
        auto* knob = new Knob(rect, controller, id, label, accent);
        frame->addView(knob);
        knobs_.push_back(knob);
    };
    auto addShapeButtons = [&](int x, int y, ParamID id, int count, const char* const* labels,
                               CColor accent, CCoord width = 56, CCoord step = 62) {
        for (int i = 0; i < count; ++i) {
            CRect rect(x + i * step, y, x + i * step + width, y + 22);
            auto* btn = new ShapeButton(rect, controller, id, i, labels[i], accent);
            frame->addView(btn);
            shapeButtons_.push_back(btn);
        }
    };

    static const char* const kGenShapeLabels[] = {"Sin", "Tri", "Saw", "Sqr", "RSaw", "SSaw"};
    static const char* const kLfoShapeLabels[] = {"Sine", "Tri", "Saw", "Sqr"};
    static const char* const kFilterLabels[] = {"LP", "HP", "BP"};
    static const char* const kSyncLabels[] = {"Free", "Tempo"};

    // Generators: in-panel output scope, shape rows, knobs, and an inline
    // pencil sub-editor for each generator's own drawable Custom waveform.
    auto addGenerator = [&](int panelLeft, ParamID startShape, ParamID endShape,
                            ParamID morph, ParamID phase, ParamID blank,
                            CColor accent, int gen) {
        // Gnome group (red hats for Yard 1, blue for Yard 2) above the scope.
        gnomeGroups_[gen] = new JumpGnomeGroup(CRect(panelLeft + 8, 128, panelLeft + 356, 168),
                                               typedController_, gen, gen == 0 ? kHatRed : kHatBlue);
        frame->addView(gnomeGroups_[gen]);
        genScopes_[gen] = new GeneratorScope(CRect(panelLeft + 8, 172, panelLeft + 356, 206),
                                             typedController_, gen, "", accent);
        frame->addView(genScopes_[gen]);

        const CCoord bx = panelLeft + 58;
        addShapeButtons(bx, 212, startShape, 6, kGenShapeLabels, accent, 37, 39);
        addShapeButtons(bx, 240, endShape, 6, kGenShapeLabels, accent, 37, 39);
        auto addCustomButton = [&](int y, ParamID id) {
            auto* btn = new ShapeButton(CRect(bx + 234, y, bx + 282, y + 22),
                                        controller, id, kCustom, "Custom", accent);
            frame->addView(btn);
            shapeButtons_.push_back(btn);
        };
        addCustomButton(212, startShape);
        addCustomButton(240, endShape);

        const CCoord kx = panelLeft + 8;
        addKnob(CRect(kx, 268, kx + 70, 410), morph, "Morph", accent);
        addKnob(CRect(kx + 72, 268, kx + 142, 410), phase, "Start Phase", accent);
        addKnob(CRect(kx + 144, 268, kx + 214, 410), blank, "Blank", accent);
        auto* pencil = new PencilEditor(CRect(panelLeft + 228, 268, panelLeft + 356, 410),
                                        typedController_, gen);
        frame->addView(pencil);
        pencilEditors_.push_back(pencil);
    };
    addGenerator(16, pAStartShape, pAEndShape, pAMorph, pAPhase, pABlank, kColorA, 0);
    addGenerator(620, pBStartShape, pBEndShape, pBMorph, pBPhase, pBBlank, kColorB, 1);

    // Oscillator / Mix: the angry gnome fills the box as a background, with a
    // horizontal 1/2 Balance fader across the top and the pitch knobs on top.
    // The axe side follows the 1/2 Balance. The panel has no title so the
    // gnome gets the full box.
    gnome_ = new GnomeView(CRect(396, 102, 604, 416));
    frame->addView(gnome_);
    balanceFader_ = new Fader(CRect(396, 104, 604, 140), controller, pBalance,
                              "1 / 2 Balance", kAccent, Fader::Orientation::kHorizontal, true);
    frame->addView(balanceFader_);
    addKnob(CRect(396, 340, 447, 412), pCoarse, "Coarse");
    addKnob(CRect(448, 340, 499, 412), pFine, "Fine");
    addKnob(CRect(500, 340, 551, 412), pUnison, "Unison");
    addKnob(CRect(552, 340, 603, 412), pUnisonDetune, "Spread");

    // Randomize buttons live in their own small pane between OSC/MIX and the
    // amp envelope.
    frame->addView(new ActionButton(CRect(396, 432, 464, 458), "JUMP", kColorA,
                                    [this]() { randomizeJump(); }));
    frame->addView(new ActionButton(CRect(468, 432, 532, 458), "SCURRY", kAccent,
                                    [this]() { randomizeScurry(); }));
    frame->addView(new ActionButton(CRect(536, 432, 604, 458), "CAT", kColorB,
                                    [this]() { randomizeCat(); }));

    // LFO 1 & LFO 2: second row, with explicit destination labels matching the
    // routing legend drawn in each panel header.
    auto addLfo = [&](int x0, ParamID rate, ParamID shape, ParamID sync,
                      ParamID toPitch, ParamID toCutoff, ParamID toAmp,
                      ParamID toMorphA, ParamID toMorphB, ParamID toBalance) {
        addShapeButtons(x0 + 56, 458, shape, 4, kLfoShapeLabels, kAccent, 44, 46);
        addShapeButtons(x0 + 244, 458, sync, 2, kSyncLabels, kAccent, 44, 46);
        const char* names[] = {"Rate", "To Pitch", "To Filter", "To Amp",
                               "To Morph 1", "To Morph 2", "To Balance"};
        const ParamID ids[] = {rate, toPitch, toCutoff, toAmp, toMorphA, toMorphB, toBalance};
        for (int i = 0; i < 7; ++i) {
            const CCoord x = x0 + 8 + i * 50;
            addKnob(CRect(x, 486, x + 46, 584), ids[i], names[i]);
        }
    };
    addLfo(16, pLfo1Rate, pLfo1Shape, pLfo1TempoSync,
           pLfo1ToPitch, pLfo1ToCutoff, pLfo1ToAmp, pLfo1ToMorphA, pLfo1ToMorphB, pLfo1ToBalance);
    addLfo(620, pLfo2Rate, pLfo2Shape, pLfo2TempoSync,
           pLfo2ToPitch, pLfo2ToCutoff, pLfo2ToAmp, pLfo2ToMorphA, pLfo2ToMorphB, pLfo2ToBalance);

    // CAT panel (filter stage): bottom row, spanning the left and middle
    // columns. Velocity-to-cutoff lives with the filter stage.
    addShapeButtons(88, 596, pFilterType, kNumFilterTypes, kFilterLabels, kAccent, 44, 48);
    {
        auto* toggle = new ToggleButton(CRect(430, 596, 590, 616), controller,
                                        pFilterKeyTrackInvert, "KEY TRACKING INVERT", kAccent);
        frame->addView(toggle);
        toggleButtons_.push_back(toggle);
    }
    addKnob(CRect(26, 622, 118, 686), pFilterCutoff, "Cutoff");
    addKnob(CRect(144, 622, 236, 686), pFilterResonance, "Reso");
    addKnob(CRect(262, 622, 354, 686), pFilterEnvAmount, "Env Amt");
    addKnob(CRect(380, 622, 472, 686), pFilterKeyTrack, "Key Trk");
    addKnob(CRect(498, 622, 590, 686), pVelToCutoff, "Vel Cutoff");
    addKnob(CRect(42, 688, 172, 752), pFilterAttack, "F Attack");
    addKnob(CRect(182, 688, 312, 752), pFilterDecay, "F Decay");
    addKnob(CRect(322, 688, 452, 752), pFilterSustain, "F Sustain");
    addKnob(CRect(462, 688, 592, 752), pFilterRelease, "F Release");

    // Amp envelope: middle column, below the randomize pane.
    addKnob(CRect(396, 496, 437, 582), pAmpAttack, "Attack");
    addKnob(CRect(439, 496, 480, 582), pAmpDecay, "Decay");
    addKnob(CRect(482, 496, 523, 582), pAmpSustain, "Sustain");
    addKnob(CRect(525, 496, 566, 582), pAmpRelease, "Release");
    addKnob(CRect(568, 496, 604, 582), pVelToAmp, "Vel Amp");

    // OUTPUT: bottom-right. Master fader, stereo peak-hold VU, real-time output
    // scope, end-of-chain wave shaper (RAGE + Soft/Hard/Fold), and the
    // switchable HARD LIMIT brickwall ceiling.
    masterFader_ = new Fader(CRect(630, 622, 674, 750), controller, pMasterVolume, "Master", kAccent);
    frame->addView(masterFader_);
    vuMeter_ = new VuMeter(CRect(680, 622, 744, 750));
    frame->addView(vuMeter_);
    outputScope_ = new OutputScope(CRect(752, 622, 976, 674), typedController_);
    frame->addView(outputScope_);
    addKnob(CRect(752, 680, 860, 750), pOutputDrive, "RAGE", kAccent);
    static const char* const kOutputShapeLabels[] = {"Soft", "Hard", "Fold"};
    for (int i = 0; i < kNumOutputShapes; ++i) {
        auto* btn = new ShapeButton(CRect(868, 682 + i * 24, 976, 682 + i * 24 + 20),
                                    controller, pOutputShape, i, kOutputShapeLabels[i], kAccent);
        frame->addView(btn);
        shapeButtons_.push_back(btn);
    }
    {
        auto* toggle = new ToggleButton(CRect(860, 596, 976, 616), controller,
                                        pOutputLimiter, "HARD LIMIT", kAccent);
        frame->addView(toggle);
        toggleButtons_.push_back(toggle);
    }

    refreshControls();
}

void YarrrGnomeEditor::refreshControls() {
    if (!controller) return;
    bool scopeDirty = false;
    for (ParamID id = 0; id < kNumParams; ++id) {
        double norm = controller->getParamNormalized(id);
        double plain = normalizedToPlain(id, norm);
        if (std::abs(currentParams_.v[id] - plain) > 1e-6) {
            currentParams_.v[id] = plain;
            scopeDirty = true;
        }
    }
    for (auto* knob : knobs_) knob->syncFromController();
    for (auto* btn : shapeButtons_) btn->syncFromController();
    for (auto* toggle : toggleButtons_) toggle->syncFromController();
    for (auto* pencil : pencilEditors_) pencil->syncFromController();
    if (scope_) scope_->syncCustomFromController(typedController_);
    if (masterFader_) masterFader_->syncFromController();
    if (balanceFader_) balanceFader_->syncFromController();
    float peakL = 0.f;
    float peakR = 0.f;
    if (typedController_) typedController_->consumeOutputPeaks(peakL, peakR);
    const float masterPeak = std::max(peakL, peakR);
    if (vuMeter_) vuMeter_->update(peakL, peakR);
    if (gnome_) gnome_->setOutputLevel(masterPeak,
                                       static_cast<float>(currentParams_.get(pOutputDrive)),
                                       static_cast<float>(currentParams_.get(pBalance)));
    for (auto* group : gnomeGroups_) {
        if (group) group->tick();
    }
    if (outputScope_) outputScope_->pull();
    for (auto* genScope : genScopes_) {
        if (genScope) genScope->pull();
    }
    if (scopeDirty && scope_) scope_->setDirty(true);
}

double YarrrGnomeEditor::randomNormalized(ParamID id) {
    const auto& info = paramInfo(id);
    if (info.isDiscrete && info.numSteps > 1) {
        std::uniform_int_distribution<int> stepDist(0, info.numSteps - 1);
        return static_cast<double>(stepDist(rng_)) / static_cast<double>(info.numSteps - 1);
    }
    std::uniform_real_distribution<double> dist(0.0, 1.0);
    return dist(rng_);
}

void YarrrGnomeEditor::setParamNormalizedAndNotify(ParamID id, double norm) {
    if (!controller) return;
    norm = std::clamp(norm, 0.0, 1.0);
    controller->beginEdit(id);
    controller->setParamNormalized(id, norm);
    controller->performEdit(id, norm);
    controller->endEdit(id);
}

void YarrrGnomeEditor::randomizeJump() {
    if (!controller) return;
    // One random drawable single-cycle waveform per generator: a small sum of
    // harmonics with random amplitudes and phases, DC-removed and peak-normalized
    // so the drawn/penciled shape fills the slot consistently.
    auto randomCycle = [this]() {
        constexpr float kTwoPi = 6.28318530717958647692f;
        std::uniform_int_distribution<int> harmonicDist(2, 7);
        std::uniform_real_distribution<float> ampDist(0.25f, 1.f);
        std::uniform_real_distribution<float> phaseDist(0.f, kTwoPi);
        const int harmonics = harmonicDist(rng_);
        std::array<float, 8> amps{};
        std::array<float, 8> phases{};
        for (int h = 0; h < harmonics; ++h) {
            amps[h] = ampDist(rng_) / static_cast<float>(h + 1);
            phases[h] = phaseDist(rng_);
        }
        CustomCycle cycle{};
        double mean = 0.0;
        for (int i = 0; i < kCustomCycleSize; ++i) {
            const float x = kTwoPi * static_cast<float>(i) / static_cast<float>(kCustomCycleSize);
            float y = 0.f;
            for (int h = 0; h < harmonics; ++h) {
                y += amps[h] * std::sin(static_cast<float>(h + 1) * x + phases[h]);
            }
            cycle[i] = y;
            mean += y;
        }
        mean /= static_cast<double>(kCustomCycleSize);
        float peak = 0.f;
        for (float& s : cycle) {
            s = static_cast<float>(s - mean);
            peak = std::max(peak, std::abs(s));
        }
        if (peak > 1e-6f) {
            for (float& s : cycle) s = s * (0.92f / peak);
        }
        return cycle;
    };
    if (typedController_) {
        typedController_->updateCustomCycle(0, randomCycle());
        typedController_->updateCustomCycle(1, randomCycle());
    }

    // Morph, start phase and blank gap for both generators.
    for (ParamID id : {pAMorph, pAPhase, pABlank, pBMorph, pBPhase, pBBlank}) {
        setParamNormalizedAndNotify(id, randomNormalized(id));
    }

    // Make the new custom waves audible: start from the generator's own Custom
    // slot and morph toward a random built-in shape (so Morph stays meaningful).
    static constexpr ParamID kStartShapes[] = {pAStartShape, pBStartShape};
    static constexpr ParamID kEndShapes[] = {pAEndShape, pBEndShape};
    for (int gen = 0; gen < 2; ++gen) {
        setParamNormalizedAndNotify(kStartShapes[gen], plainToNormalized(kStartShapes[gen], kCustom));
        const int endShape = static_cast<int>(rng_() % static_cast<unsigned>(kNumBuiltinShapes));
        setParamNormalizedAndNotify(kEndShapes[gen],
                                    plainToNormalized(kEndShapes[gen], endShape));
    }
}

void YarrrGnomeEditor::randomizeScurry() {
    if (!controller) return;
    static constexpr ParamID kLfoParams[] = {
        pLfo1Rate, pLfo1Shape, pLfo1TempoSync,
        pLfo1ToPitch, pLfo1ToCutoff, pLfo1ToAmp,
        pLfo1ToMorphA, pLfo1ToMorphB, pLfo1ToBalance,
        pLfo2Rate, pLfo2Shape, pLfo2TempoSync,
        pLfo2ToPitch, pLfo2ToCutoff, pLfo2ToAmp,
        pLfo2ToMorphA, pLfo2ToMorphB, pLfo2ToBalance
    };
    for (ParamID id : kLfoParams) setParamNormalizedAndNotify(id, randomNormalized(id));
}

void YarrrGnomeEditor::randomizeCat() {
    if (!controller) return;
    static constexpr ParamID kFilterParams[] = {
        pFilterType, pFilterCutoff, pFilterResonance, pFilterEnvAmount,
        pFilterKeyTrack, pFilterKeyTrackInvert,
        pFilterAttack, pFilterDecay, pFilterSustain, pFilterRelease,
        pVelToCutoff
    };
    for (ParamID id : kFilterParams) setParamNormalizedAndNotify(id, randomNormalized(id));
}

} // namespace Vst
} // namespace Steinberg
