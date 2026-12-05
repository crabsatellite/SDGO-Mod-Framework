#pragma once
#include "sdgo/unit_form_graph.h"
#include "sdgo/script_registration.h"
#include "sdgo/unit_battle_definition.h"
#include <algorithm>
#include <cstring>
#include <set>
#include <stdexcept>

namespace sdgo::unit_forms {
namespace graph_format {
constexpr std::size_t kMaxBytes = 8u * 1024u * 1024u;
constexpr std::size_t kMaxAuthorityBytes=160+kMaxBytes+4096*(4+kBattleDefinitionBytes);
class Reader {
public:
    const std::vector<std::uint8_t>& bytes;std::size_t at = 0;
    explicit Reader(const std::vector<std::uint8_t>& data) : bytes(data) {}
    void require(bool condition, const char* reason) { if (!condition) throw std::runtime_error(reason); }
    std::uint32_t word() {
        require(at <= bytes.size() && bytes.size()-at >= 4, "truncated unit form integer");
        std::uint32_t result = 0;std::memcpy(&result, bytes.data()+at, 4);at += 4;return result;
    }
    std::string hash() {
        require(at <= bytes.size() && bytes.size()-at >= 32, "truncated unit form SHA-256");
        const char hex[] = "0123456789abcdef";std::string result;
        for (unsigned i = 0; i < 32; ++i) { const auto c = bytes[at++];result += hex[c >> 4];result += hex[c & 15]; }
        return result;
    }
    std::string owner() {
        const auto size = word();require(size && size <= 128 && size <= bytes.size()-at, "unit form owner text extent");
        std::string result(reinterpret_cast<const char*>(bytes.data()+at), size);at += size;return result;
    }
    void magic(const char* value) { require(bytes.size() >= 8 && !std::memcmp(bytes.data(), value, 8), "unit form runtime magic");at = 8; }
    std::vector<GraphOwner> owners(std::uint32_t count, bool conditional) {
        require(count && count <= 512, "unit form runtime owner count");
        std::vector<GraphOwner> result;std::size_t total = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            GraphOwner entry;entry.owner = owner();entry.revisionSha256 = hash();
            auto size = word();require(size && size <= 4096, "unit form runtime root count");
            std::uint32_t previous = 0;
            for (std::uint32_t j = 0; j < size; ++j) {
                const auto id = word();require(id > previous && id >= 10001 && id <= 30000, "unit form runtime root order/domain");
                entry.roots.push_back(id);previous = id;
            }
            size = word();require(size && size <= 4096 && total + size <= 16384, "unit form runtime node count");total += size;previous = 0;
            for (std::uint32_t j = 0; j < size; ++j) {
                GraphNode node;node.id = word();node.target = word();node.origin = static_cast<NodeOrigin>(word());
                require(node.id > previous, "unit form runtime node order");previous = node.id;
                node.clientSha256 = hash();node.serverSha256 = hash();entry.nodes.push_back(std::move(node));
            }
            if (conditional) {
                const auto families = word();
                require(families <= entry.roots.size(), "unit form runtime conditional family count");
                std::uint32_t previousRoot = 0;
                for (std::uint32_t j = 0; j < families; ++j) {
                    FamilyRoutes family;
                    family.root = word();
                    require(family.root > previousRoot, "unit form runtime conditional root order");
                    previousRoot = family.root;
                    const auto routes = word();
                    require(routes && routes <= 256, "unit form runtime conditional route count");
                    for (std::uint32_t k = 0; k < routes; ++k) {
                        FormRoute route;
                        route.from = word();
                        route.to = word();
                        route.event.kind = static_cast<FormEventKind>(word());
                        route.event.value = word();
                        family.routes.push_back(route);
                    }
                    entry.families.push_back(std::move(family));
                }
            }
            result.push_back(std::move(entry));
        }
        return result;
    }
};

struct Candidate {
    bool conditional;
    std::uint32_t payloadBytes;
    std::vector<GraphOwner> owners;
};

inline Candidate ReadCandidate(const std::vector<std::uint8_t>& bytes) {
    Reader reader(bytes);
    reader.require(bytes.size() >= 64 && bytes.size() <= 64 + kMaxBytes,
                   "unit form candidate byte budget");
    const bool conditional = !std::memcmp(bytes.data(), "SDGOUF2\0", 8);
    reader.magic(conditional ? "SDGOUF2\0" : "SDGOUF1\0");
    reader.require(reader.word() == (conditional ? 2u : 1u) && reader.word() == 64,
                   "unit form candidate version/header");
    const auto count = reader.word(), size = reader.word();
    reader.require(size == bytes.size() - 64, "unit form candidate extent");
    const auto digest = reader.hash();
    reader.require(reader.word() == 0 && reader.word() == 0, "unit form candidate reserved bytes");
    reader.require(scripts::Sha256(std::vector<std::uint8_t>(bytes.begin() + 64, bytes.end())) == digest,
                   "unit form payload SHA-256 differs");
    auto owners = reader.owners(count, conditional);
    reader.require(reader.at == bytes.size(), "unit form candidate trailing bytes");
    return {conditional, size, std::move(owners)};
}
}

class InstalledGraphAuthority final : public GraphAuthority {
public:
    std::string revision(const std::string& owner) const override {
        const auto found = owners_.find(owner);return found == owners_.end() ? "" : found->second.revisionSha256;
    }
    bool entry(const std::string& owner, std::uint32_t root) const override {
        const auto found = owners_.find(owner);if (found == owners_.end()) return false;
        for (auto id : found->second.roots) if (id == root) return true;
        return false;
    }
    bool unit(const std::string& owner, const GraphNode& node) const override {
        const auto found = owners_.find(owner);if (found == owners_.end()) return false;
        for (const auto& allowed : found->second.nodes)
            if (allowed.id == node.id) return allowed.target == node.target && allowed.origin == node.origin &&
                allowed.clientSha256 == node.clientSha256 && allowed.serverSha256 == node.serverSha256;
        return false;
    }
    bool routes(const std::string& owner, const FamilyRoutes& offered) const override {
        const auto found = owners_.find(owner);
        if (found == owners_.end()) return false;
        for (const auto& family : found->second.families) {
            if (family.root != offered.root || family.routes.size() != offered.routes.size()) continue;
            return std::equal(family.routes.begin(), family.routes.end(), offered.routes.begin(),
                [](const FormRoute& a, const FormRoute& b) {
                    return a.from == b.from && a.to == b.to &&
                           a.event.kind == b.event.kind && a.event.value == b.event.value;
                });
        }
        return false;
    }
private:
    friend class GraphRuntimeInput;
    std::map<std::string, GraphOwner> owners_;
};

class GraphRuntimeInput {
public:
    std::vector<GraphOwner> candidates;
    InstalledGraphAuthority authority;
    std::shared_ptr<const GraphBindings> bindings;
    std::string candidateSha256, serverFingerprint;
    // Present only in independently installed v2 authority, never inferred
    // from candidate content. A v1 capture-only authority has no witnesses.
    std::map<std::uint32_t,BattleDefinition> nativeDefinitions;
    bool Parse(const std::vector<std::uint8_t>& candidate, const std::vector<std::uint8_t>& trusted, std::string& error) {
        candidates.clear();authority = {};bindings.reset();candidateSha256.clear();serverFingerprint.clear();nativeDefinitions.clear();error.clear();
        try {
            auto parsed = graph_format::ReadCandidate(candidate);
            const bool conditional = parsed.conditional;
            const auto count = parsed.owners.size();
            const auto size = parsed.payloadBytes;
            auto& requested = parsed.owners;
            graph_format::Reader installation(trusted);
            installation.require(trusted.size() >= 128 && trusted.size() <= graph_format::kMaxAuthorityBytes, "unit form authority byte budget");
            const bool native=!std::memcmp(trusted.data(),"SDGOUA2\0",8);const unsigned header=native?160u:128u;
            installation.magic(native?"SDGOUA2\0":"SDGOUA1\0");
            installation.require(installation.word() == (native?2u:1u) && installation.word() == header, "unit form authority version/header");
            const auto owners = installation.word(), extent = installation.word();
            installation.require(owners == count && extent == size, "unit form authority extent/count");
            const auto candidateHash = installation.hash(), fingerprint = installation.hash();
            installation.require(installation.hash() == "f74d16037fc8f4fe49a8041488aabd1948df1b1a9f2d125de9dad4a2347b63a4", "unit form authority host differs");
            std::string nativeDigest;std::uint32_t nativeCount=0;
            if(native){nativeDigest=installation.hash();nativeCount=installation.word();
                installation.require(nativeCount&&nativeCount<=4096&&installation.word()==0,"unit form native witness count/reserved");}
            else installation.require(installation.word()==0&&installation.word()==0,"unit form authority reserved bytes");
            const auto nativeBytes=static_cast<std::size_t>(nativeCount)*(4+kBattleDefinitionBytes);
            installation.require(trusted.size()==header+size+nativeBytes,"unit form authority total extent");
            installation.require(candidateHash == scripts::Sha256(candidate), "unit form candidate differs from installed authority");
            installation.require(!std::memcmp(candidate.data()+64, trusted.data()+header, size), "unit form installed graph payload differs");
            auto allowed = installation.owners(owners, conditional);installation.require(installation.at == header+size, "unit form authority graph extent differs");
            InstalledGraphAuthority resolved;
            for (const auto& owner : allowed)
                installation.require(resolved.owners_.emplace(owner.owner, owner).second, "unit form authority repeats owner");
            std::string reason;auto policy = GraphBindings::Build(requested, resolved, reason);
            installation.require(bool(policy), reason.empty() ? "unit form policy rejected" : reason.c_str());
            std::map<std::uint32_t,BattleDefinition> definitions;
            if(native){
                const auto start=installation.at;
                installation.require(scripts::Sha256(std::vector<std::uint8_t>(trusted.begin()+start,trusted.end()))==nativeDigest,"unit form native witness SHA-256 differs");
                std::map<std::uint32_t,std::uint32_t> targets;
                for(const auto& owner:requested)for(const auto& node:owner.nodes)targets.emplace(node.id,node.target);
                installation.require(targets.size()==nativeCount,"unit form native witness node coverage differs");
                std::uint32_t previous=0;
                for(std::uint32_t i=0;i<nativeCount;++i){
                    const auto id=installation.word();installation.require(id>previous&&targets.count(id),"unit form native witness identity/order differs");previous=id;
                    BattleDefinition definition{};
                    installation.require(installation.at<=trusted.size()&&trusted.size()-installation.at>=definition.size(),"truncated unit form native witness");
                    std::memcpy(definition.data(),trusted.data()+installation.at,definition.size());installation.at+=definition.size();
                    installation.require(DefinitionWord(definition,0)==id&&DefinitionWord(definition,0xc)==targets.at(id),"unit form native witness identity/edge differs");
                    definitions.emplace(id,definition);
                }
            }
            installation.require(installation.at==trusted.size(),"unit form authority trailing bytes");
            candidates = std::move(requested);authority = std::move(resolved);bindings = std::move(policy);
            candidateSha256 = candidateHash;serverFingerprint = fingerprint;nativeDefinitions=std::move(definitions);return true;
        } catch (const std::exception& exception) { error = exception.what();return false; }
    }
};
} // namespace sdgo::unit_forms
