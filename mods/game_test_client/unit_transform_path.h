#pragma once
#include <charconv>
#include <cstddef>
#include <string_view>
#include <cstdint>
#include <cstring>

namespace sdgo_test::transforms {
inline constexpr unsigned MaxSteps=16;
struct Record { const unsigned char* data=nullptr; std::size_t bytes=0; };
struct Path {
    unsigned steps=0;
    std::uint32_t ids[MaxSteps+1]{};
    bool contains(std::uint32_t id)const {
        for(unsigned i=0;i<=steps;++i)if(ids[i]==id)return true;
        return false;
    }
};

// A test may pin a path that record defaults cannot describe. These IDs are
// expectations only; normal client input and the server still select the route.
template<class Lookup>
bool BuildExpected(std::string_view text, std::uint32_t root, unsigned steps,
                   Lookup lookup, Path& output, const char*& error) {
    output = {};
    error = "native expected transform path is invalid";
    if (!root || !steps || steps > MaxSteps) return false;
    Path candidate{};
    candidate.steps = steps;
    for (unsigned i = 0; i <= steps; ++i) {
        const auto separator = text.find(',');
        if ((separator == std::string_view::npos) != (i == steps)) return false;
        const auto token = text.substr(0, separator);
        if (token.empty() || token.front() == '0') return false;
        auto& id = candidate.ids[i];
        const auto parsed = std::from_chars(token.data(), token.data() + token.size(), id);
        if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size() ||
            !id || id > 0x7fffffffu || (i ? id == candidate.ids[i - 1] : id != root)) return false;
        const auto record = lookup(id);
        std::uint32_t actual = 0;
        if (!record.data || record.bytes != 4976) return false;
        std::memcpy(&actual, record.data, sizeof(actual));
        if (actual != id || record.data[4]) return false;
        if (i < steps) text.remove_prefix(separator + 1);
    }
    output = candidate;
    error = nullptr;
    return true;
}

// Read the actual native records. A bounded path may enter a cycle without
// returning to its entry variant. Nothing supplies an invented reverse edge.
template<class Lookup>
bool Build(std::uint32_t root,unsigned steps,bool requireReciprocal,Lookup lookup,Path& output,const char*& error,bool allowSelf=false){
    output={};error=nullptr;
    if(!root||!steps||steps>MaxSteps||(requireReciprocal&&steps!=2)){
        error="native transform path step count/root is invalid";return false;
    }
    Path candidate{};candidate.steps=steps;candidate.ids[0]=root;
    for(unsigned i=0;i<=steps;++i){
        const auto id=candidate.ids[i];const Record record=lookup(id);std::uint32_t actual=0,target=0;
        if(!record.data||record.bytes!=4976){error="native transform path record is missing or incomplete";return false;}
        std::memcpy(&actual,record.data,4);
        if(actual!=id||record.data[4]){error="native transform path record identity/security differs";return false;}
        if(i==steps)break;
        std::memcpy(&target,record.data+316,4);
        if(!target||(target==id&&!allowSelf)){error="native transform path has no distinct next form";return false;}
        if(allowSelf&&(target!=root||id!=root||!requireReciprocal)){
            error="self-transform inspection requires one complete self-referencing record";return false;
        }
        candidate.ids[i+1]=target;
    }
    if(requireReciprocal&&candidate.ids[2]!=root){
        error="two-form roundtrip requires reciprocal original transform references";return false;
    }
    output=candidate;return true;
}
}
