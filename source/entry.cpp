#include "controller.h"
#include "pluginids.h"
#include "processor.h"

#include "public.sdk/source/main/pluginfactory.h"

#define stringPluginName "Yarrr Gnome"
#define stringCompanyName "Yarrr Gnome"
#define stringCompanyWeb "https://github.com/steinbergmedia/vst3sdk"
#define stringCompanyEmail "mailto:developer@example.com"
#define FULL_VERSION_STR "1.0.0"

BEGIN_FACTORY_DEF(stringCompanyName, stringCompanyWeb, stringCompanyEmail)

DEF_CLASS2(INLINE_UID_FROM_FUID(Steinberg::Vst::YarrrGnomeProcessorUID),
           Steinberg::PClassInfo::kManyInstances,
           kVstAudioEffectClass,
           stringPluginName,
           Steinberg::Vst::kDistributable,
           YarrrGnomeCategory,
           FULL_VERSION_STR,
           kVstVersionString,
           Steinberg::Vst::YarrrGnomeProcessor::createInstance)

DEF_CLASS2(INLINE_UID_FROM_FUID(Steinberg::Vst::YarrrGnomeControllerUID),
           Steinberg::PClassInfo::kManyInstances,
           kVstComponentControllerClass,
           stringPluginName " Controller",
           0,
           "",
           FULL_VERSION_STR,
           kVstVersionString,
           Steinberg::Vst::YarrrGnomeController::createInstance)

END_FACTORY
