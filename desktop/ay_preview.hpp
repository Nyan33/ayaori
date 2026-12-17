// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>

namespace ayaori {
struct Plan;
struct AyBinding;
namespace devices { class Player; }
namespace sdk { class Bank; }
}
namespace ui::native {
struct Program;

// One UI producer and one audio consumer. Only a pinned, restored ABI2
// instrument may enter this dry audition path. No song print is reused.
class Audition {
public:
    Audition();
    ~Audition();
    void prepare(int track,std::shared_ptr<const Program>,
                 std::shared_ptr<const ayaori::AyBinding>,std::shared_ptr<const ayaori::sdk::Bank>,
                 uint32_t parameter=0,int program=0);
    // owner 0: timed Piano Roll tap. Editors and typing keys own distinct IDs.
    bool note(uint64_t owner,int midi,float velocity,int command,bool timed);
    bool release(uint64_t owner);
    bool active() const;
    void stop();
    void collect();
    bool mix(float*,int,const ayaori::Plan*,ayaori::devices::Player*,int position) noexcept;
private:
    struct Patch;
    std::unique_ptr<Patch> current,retired;
    std::atomic<Patch*> visible{},reading{};
    unsigned session=0;
};
}
