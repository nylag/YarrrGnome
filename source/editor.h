#pragma once

#include "parameters.h"
#include "wavetables.h"

#include "public.sdk/source/vst/vstguieditor.h"

#include <random>
#include <string>
#include <vector>

namespace Steinberg {
namespace Vst {

namespace duieditor {
class Knob;
class ShapeButton;
class ToggleButton;
class Fader;
class VuMeter;
class WaveScope;
class OutputScope;
class GeneratorScope;
class GnomeView;
class HintBubbleView;
class JumpRowView;
class ActionButton;
class PencilEditor;
} // namespace duieditor

class YarrrGnomeController;

class YarrrGnomeEditor : public VSTGUIEditor {
public:
    explicit YarrrGnomeEditor(void* controller);
    ~YarrrGnomeEditor() override;

    bool PLUGIN_API open(void* parent, const VSTGUI::PlatformType& platformType) override;
    void PLUGIN_API close() override;
    VSTGUI::CMessageResult notify(VSTGUI::CBaseObject* sender, const char* message) override;

    EditController* getEditController() const { return controller; }
    const yarrrgnome::ParamValues& currentParams() const { return currentParams_; }

private:
    void buildUI();
    void refreshControls();
    double randomNormalized(ParamID id);
    void setParamNormalizedAndNotify(ParamID id, double norm);
    void randomizeJump();
    void randomizeScurry();
    void randomizeCat();

    YarrrGnomeController* typedController_ = nullptr;
    yarrrgnome::ParamValues currentParams_;
    std::vector<duieditor::Knob*> knobs_;
    std::vector<duieditor::ShapeButton*> shapeButtons_;
    std::vector<duieditor::ToggleButton*> toggleButtons_;
    std::vector<duieditor::PencilEditor*> pencilEditors_;
    duieditor::Fader* masterFader_ = nullptr;
    duieditor::VuMeter* vuMeter_ = nullptr;
    duieditor::WaveScope* scope_ = nullptr;
    duieditor::OutputScope* outputScope_ = nullptr;
    duieditor::GeneratorScope* genScopes_[2] = {nullptr, nullptr};
    duieditor::GnomeView* gnome_ = nullptr;
    duieditor::HintBubbleView* hintBubble_ = nullptr;
    duieditor::JumpRowView* jumpRow_ = nullptr;
    bool gnomeHover_ = false;
    int hoverTicks_ = 0;
    std::mt19937 rng_{std::random_device{}()};
};

} // namespace Vst
} // namespace Steinberg
