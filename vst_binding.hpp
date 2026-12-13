// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ayaori {
struct VstBinding {
    static constexpr std::size_t MaxState = 256 * 1024;
    std::string classId, binarySha;
    std::vector<std::uint8_t> state;
    static bool hex(std::string_view s, std::size_t length) {
        return s.size()==length && std::all_of(s.begin(),s.end(),[](char c) {
            return (c>='0'&&c<='9') || (c>='a'&&c<='f');
        });
    }
    bool valid() const {
        return hex(classId,32) && hex(binarySha,64) && !state.empty() && state.size()<=MaxState;
    }
    bool operator==(const VstBinding&) const=default;
};
struct ExternalInstrument {
    std::shared_ptr<const VstBinding> binding;
    bool valid() const { return !binding || binding->valid(); }
    bool operator==(const ExternalInstrument& other) const {
        return binding==other.binding || (binding && other.binding && *binding==*other.binding);
    }
};
struct VstInsert {
    ExternalInstrument source;
    int mix=100;
    bool bypass=false;
    bool valid() const {
        return source.valid() && mix>=0 && mix<=100 && (source.binding || (mix==100 && !bypass));
    }
    bool enabled() const noexcept {return source.binding && mix>0 && !bypass;}
    bool operator==(const VstInsert&) const=default;
};

}
