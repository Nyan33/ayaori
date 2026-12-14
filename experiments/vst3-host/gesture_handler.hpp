// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace ayaori::probe {
using namespace Steinberg;
using namespace Steinberg::Vst;
struct ExposedControl {
    ParamID id;
    std::string name;
    double value;
    int steps;
    bool automate;
    std::string units,display;
};
struct GestureResult {
    ParamID id;
    double value;
};
// Connected only inside the isolated worker while the actual editor is open.
// No UI events are fabricated from the parameter list or processor feedback.
class GestureHandler final:public U::Implements<U::Directly<IComponentHandler>> {
    std::vector<ExposedControl> fields;
    const std::thread::id thread=std::this_thread::get_id();
    bool armed=false,ready=false;
    const ExposedControl* active=nullptr;
    double last=0;
    std::optional<GestureResult> result;
    void offerList(){
        cancel();
        // This reserved value is not a parameter ID. The host can offer
        // its list without accepting another change in this gesture.
        result=GestureResult{kNoParamId,0.};
    }
public:
    explicit GestureHandler(const std::vector<ExposedControl>& controls):fields(controls){}
    void arm(){active=nullptr;ready=false;result.reset();armed=true;}
    void cancel(){active=nullptr;ready=false;result.reset();armed=false;}
    auto take() const{return result;}
    tresult PLUGIN_API beginEdit(ParamID id) override{
        if(thread!=std::this_thread::get_id() || !armed || active || id==kNoParamId)return kResultFalse;
        auto found=std::find_if(fields.begin(),fields.end(),[&](const auto& c){return c.id==id && c.automate;});
        if(found==fields.end()){
            offerList();
            return kResultFalse;
        }
        active=&*found;ready=false;return kResultOk;
    }
    tresult PLUGIN_API performEdit(ParamID id,ParamValue value) override{
        if(thread!=std::this_thread::get_id() || !armed || !active || active->id!=id)return kResultFalse;
        if(!std::isfinite(value) || value<0 || value>1){
            active=nullptr;ready=false;return kInvalidArgument;
        }
        last=active->steps ? std::round(value*active->steps)/active->steps : value;
        ready=true;return kResultOk;
    }
    tresult PLUGIN_API endEdit(ParamID id) override{
        if(thread!=std::this_thread::get_id() || !armed || !active || active->id!=id)return kResultFalse;
        const double start=active->steps?std::round(active->value*active->steps)/active->steps:active->value;
        if(ready && std::abs(last-start)>1.e-9){
            armed=false;
            result=GestureResult{id,last};
        }
        ready=false;active=nullptr;
        return kResultOk;
    }
    tresult PLUGIN_API restartComponent(int32 flags) override{
        // A preset restore or parameter reconfiguration can wrap a batch
        // of unrelated values in apparently valid edits. Don't report a
        // stale result from that batch as the operator's single gesture.
        if(thread!=std::this_thread::get_id())return kResultFalse;
        if((armed || result) && (flags&(kReloadComponent|kParamValuesChanged|kParamTitlesChanged))){
            offerList();
        }
        return kNotImplemented;
    }
};
#ifdef AYAORI_VST_CAPTURE_VIEW
std::optional<GestureResult> captureView(IEditController&,const std::vector<ExposedControl>&);
#endif
}
