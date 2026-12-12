// SPDX-License-Identifier: GPL-3.0-only
#include "state_buffer.h"
#include <array>
#include <iostream>
#include <limits>

using namespace Steinberg;
using ayaori::probe::StateBuffer;

static void check(bool valid) {
    if(!valid) throw std::runtime_error("unexpected state stream result");
}

int main() try {
    auto bytes=owned(new StateBuffer);
    int32 count=-1;
    int64 cursor=-1;
    std::array<char,4> sample={'a','b','c','d'},out{};
    check(bytes->write(sample.data(),4,&count)==kResultOk && count==4 && bytes->size()==4);
    check(bytes->seek(-2,IBStream::kIBSeekEnd,&cursor)==kResultOk && cursor==2);
    check(bytes->write(sample.data(),1,nullptr)==kResultOk && bytes->size()==4);
    check(bytes->seek(-1,IBStream::kIBSeekCur,nullptr)==kResultOk);
    check(bytes->tell(&cursor)==kResultOk && cursor==2);
    check(bytes->read(out.data(),4,&count)==kResultOk && count==2 && out[0]=='a' && out[1]=='d');
    check(bytes->read(out.data(),4,&count)==kResultOk && count==0);
    check(bytes->rewindForRead()->read(out.data(),4,&count)==kResultOk && count==4 &&
          out[0]=='a' && out[1]=='b' && out[2]=='a' && out[3]=='d');
    check(bytes->rewindForRead()->write(sample.data(),1,&count)!=kResultOk && count==0 && !bytes->good());
    for(int64 invalid : {std::numeric_limits<int64>::min(),std::numeric_limits<int64>::max()}) {
        auto bad=owned(new StateBuffer);
        check(bad->seek(invalid,IBStream::kIBSeekCur,nullptr)!=kResultOk && !bad->good());
    }
    for(int32 invalid : {-1,StateBuffer::limit+1}) {
        auto bad=owned(new StateBuffer);
        check(bad->write(sample.data(),invalid,&count)!=kResultOk && count==0 && !bad->size());
    }
    check(owned(new StateBuffer)->read(nullptr,1,&count)!=kResultOk);
    check(owned(new StateBuffer)->write(nullptr,1,&count)!=kResultOk);
    check(owned(new StateBuffer)->seek(0,1234,nullptr)!=kResultOk);
    std::cout << "STATE_BUFFER_OK bounds, invalid offsets, short reads, sealing and rewind\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
