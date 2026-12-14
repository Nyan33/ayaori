// SPDX-License-Identifier: GPL-3.0-only
#include "gesture_handler.hpp"
#include "src/devices/tests/check.hpp"
#include <iostream>
#include <limits>

using namespace ayaori::probe;
int main(){
    const std::vector<ExposedControl> fields{
        {0,"Time",.25,0,true,{},{}},{7,"Mode",.5,2,true,{},{}},{8,"Local",0,1,false,{},{}},
        {kNoParamId,"Invalid",0,1,true,{},{}}
    };
    auto handler=owned(new GestureHandler(fields));
    auto& h=*handler;
    CHECK(h.beginEdit(0)!=kResultOk);
    h.arm();
    bool refused=false;
    std::thread background([&]{
        refused=h.beginEdit(0)!=kResultOk && h.performEdit(0,.1)!=kResultOk &&
            h.endEdit(0)!=kResultOk && h.restartComponent(kParamValuesChanged)!=kResultOk;
    });
    background.join();
    CHECK(refused && !h.take());
    auto second=owned(new GestureHandler(fields));
    CHECK(second->beginEdit(0)!=kResultOk && !h.take());
    CHECK(h.performEdit(0,.1)!=kResultOk && h.endEdit(0)!=kResultOk);
    CHECK(h.beginEdit(kNoParamId)!=kResultOk && !h.take());
    for(ParamID unsupported:{8u,9u}){
        CHECK(h.beginEdit(unsupported)!=kResultOk && h.take() && h.take()->id==kNoParamId);
        CHECK(h.beginEdit(0)!=kResultOk && h.performEdit(0,.1)!=kResultOk &&
              h.endEdit(0)!=kResultOk && h.take()->id==kNoParamId);
        h.arm();
    }
    CHECK(h.beginEdit(0)==kResultOk && h.beginEdit(7)!=kResultOk);
    CHECK(h.performEdit(7,.5)!=kResultOk && h.endEdit(7)!=kResultOk);
    CHECK(h.endEdit(0)==kResultOk && !h.take()); // no movement
    CHECK(h.beginEdit(7)==kResultOk && h.performEdit(7,.56)==kResultOk && h.endEdit(7)==kResultOk);
    CHECK(!h.take()); // quantized no-op
    CHECK(h.beginEdit(0)==kResultOk && h.performEdit(0,.75)==kResultOk);
    h.cancel();h.arm();
    CHECK(h.endEdit(0)!=kResultOk && !h.take());
    CHECK(h.beginEdit(0)==kResultOk && h.performEdit(0,std::numeric_limits<double>::quiet_NaN())!=kResultOk);
    CHECK(h.endEdit(0)!=kResultOk && !h.take());
    CHECK(h.beginEdit(0)==kResultOk && h.performEdit(0,.33)==kResultOk && h.performEdit(0,.91)==kResultOk);
    CHECK(h.endEdit(0)==kResultOk && h.take() && h.take()->id==0 && h.take()->value==.91);
    CHECK(h.beginEdit(7)!=kResultOk);
    h.restartComponent(kParamValuesChanged);
    CHECK(h.take() && h.take()->id==kNoParamId);
    h.arm();
    CHECK(h.beginEdit(7)==kResultOk && h.performEdit(7,.1)==kResultOk);
    h.restartComponent(kParamTitlesChanged);
    CHECK(h.endEdit(7)!=kResultOk && h.take() && h.take()->id==kNoParamId);
    h.arm();
    CHECK(h.beginEdit(7)==kResultOk && h.performEdit(7,.93)==kResultOk && h.endEdit(7)==kResultOk);
    CHECK(h.take() && h.take()->value==1.);
    std::cout<<"VST3 component handler: edit order, id 0, cancellation, stale end, unsupported, hold and one-shot capture\n";
}
