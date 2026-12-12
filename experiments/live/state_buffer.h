// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace ayaori::probe {
using namespace Steinberg;
using namespace Steinberg::Vst;

// UI thread only. Bound opaque chunks even when the instrument does not
// predeclare their size. Never expose the plug-in's paths or preset bytes.
class StateBuffer final : public U::Implements<U::Directly<IBStream>> {
    std::vector<unsigned char> data;
    size_t cursor=0;
    bool sealed=false,invalid=false;
    tresult reject() { invalid=true; return kInvalidArgument; }
public:
    static constexpr int32 limit=2*1024*1024;
    size_t size() const { return data.size(); }
    bool good() const { return !invalid; }
    IBStream* rewindForRead() {
        if (invalid) throw std::runtime_error("invalid VST state stream");
        sealed=true;
        cursor=0;
        return this;
    }
    tresult PLUGIN_API read(void* out,int32 count,int32* read) override {
        if (read) *read=0;
        if (count<0 || (!out && count) || invalid) return reject();
        const auto n=std::min(static_cast<size_t>(count),data.size()-cursor);
        if(n) std::memcpy(out,data.data()+cursor,n);
        cursor+=n;
        if(read) *read=static_cast<int32>(n);
        return kResultOk;
    }
    tresult PLUGIN_API write(void* input,int32 count,int32* written) override {
        if(written) *written=0;
        if(invalid || sealed || count<0 || (!input && count) ||
           static_cast<size_t>(count)>limit-cursor) return reject();
        const size_t end=cursor+static_cast<size_t>(count);
        if(end>data.size()) {
            try { data.resize(end); }
            catch(...) { invalid=true; return kOutOfMemory; }
        }
        if(count) std::memcpy(data.data()+cursor,input,count);
        cursor=end;
        if(written) *written=count;
        return kResultOk;
    }
    tresult PLUGIN_API seek(int64 offset,int32 mode,int64* result) override {
        const int64 base=mode==kIBSeekSet?0:mode==kIBSeekCur?static_cast<int64>(cursor):
                         mode==kIBSeekEnd?static_cast<int64>(data.size()):-1;
        if(invalid || base<0 || offset < -base || offset > static_cast<int64>(data.size())-base)
            return reject();
        cursor=static_cast<size_t>(base+offset);
        if(result) *result=static_cast<int64>(cursor);
        return kResultOk;
    }
    tresult PLUGIN_API tell(int64* result) override {
        if(!result || invalid) return reject();
        *result=static_cast<int64>(cursor);
        return kResultOk;
    }
};

struct SavedState {
    IPtr<StateBuffer> processor=owned(new StateBuffer);
    IPtr<StateBuffer> ui=owned(new StateBuffer);

    void capture(IComponent& c,IEditController& controller) {
        if(c.getState(processor.get())!=kResultOk || !processor->good() || !processor->size())
            throw std::runtime_error("no complete processor state");
        const auto result=controller.getState(ui.get());
        // A separate UI-only chunk is optional. Reject a partial failed
        // write, but do not require a stateless controller to invent data.
        if(!ui->good() || (result!=kResultOk && (ui->size() ||
           (result!=kNotImplemented && result!=kResultFalse))))
            throw std::runtime_error("invalid controller state");
    }
    void restore(IComponent& c,IEditController& controller) {
        if(!processor->size() || c.setState(processor->rewindForRead())!=kResultOk ||
           !processor->good()) throw std::runtime_error("processor state rejected");
        if(controller.setComponentState(processor->rewindForRead())!=kResultOk ||
           !processor->good()) throw std::runtime_error("controller rejected processor state");
        if(ui->size() && (controller.setState(ui->rewindForRead())!=kResultOk || !ui->good()))
            throw std::runtime_error("controller state rejected");
    }
};
} // namespace ayaori::probe
