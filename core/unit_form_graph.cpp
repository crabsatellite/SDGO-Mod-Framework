#include "sdgo/unit_form_graph.h"
#include <algorithm>
#include <set>
#include <tuple>

namespace sdgo::unit_forms {
namespace {
bool Id(std::uint32_t id) { return id >= 10001 && id <= 30000; }
bool Hash(const std::string& hash) {
    if (hash.size() != 64) return false;
    for (const char c : hash) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}
bool OwnerName(const std::string& value) {
    if (value.empty() || value.size() > 128) return false;
    for (std::size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (!(letter || (i && (c == '.' || c == '_' || c == '-')))) return false;
    }
    return true;
}
bool ValidEvent(const FormEvent event) {
    switch (event.kind) {
    case FormEventKind::manual:
        return event.value == 0;
    case FormEventKind::skill_active:
    case FormEventKind::skill_inactive:
        return event.value > 0 && event.value <= 9999999;
    case FormEventKind::weapon_use:
        return event.value >= 1 && event.value <= 3;
    case FormEventKind::elapsed_in_form:
        return event.value > 0 && event.value <= 600000;
    }
    return false;
}
bool Same(const GraphNode& a, const GraphNode& b) {
    return a.id == b.id && a.target == b.target && a.origin == b.origin &&
           a.clientSha256 == b.clientSha256 && a.serverSha256 == b.serverSha256;
}
}

std::shared_ptr<const GraphBindings> GraphBindings::Build(const std::vector<GraphOwner>& candidates,
                                                         const GraphAuthority& authority, std::string& error) {
    error.clear();
    auto reject = [&](const char* reason)->std::shared_ptr<const GraphBindings> { error = reason;return {}; };
    if (candidates.empty() || candidates.size() > 512) return reject("unit form owner count budget");
    auto result = std::make_shared<GraphBindings>();
    std::map<std::uint32_t, GraphNode> identities;std::size_t total = 0;
    for (const auto& candidate : candidates) {
        if (!OwnerName(candidate.owner) || !Hash(candidate.revisionSha256) ||
            result->owners_.count(candidate.owner) || authority.revision(candidate.owner) != candidate.revisionSha256)
            return reject("unit form owner/revision is not authorized");
        if (candidate.nodes.empty() || candidate.nodes.size() > 4096 || candidate.roots.empty() || candidate.roots.size() > 4096)
            return reject("unit form node/root count budget");
        Owner owner;
        for (const auto& node : candidate.nodes) {
            if (!Id(node.id) || (node.target && !Id(node.target)) || !Hash(node.clientSha256) || !Hash(node.serverSha256) ||
                (node.origin != NodeOrigin::owned && node.origin != NodeOrigin::original))
                return reject("unit form node domain/origin/hash differs");
            if (!authority.unit(candidate.owner, node)) return reject("unit form installed record authority differs");
            if (!owner.nodes.emplace(node.id, node).second) return reject("unit form node is repeated");
            const auto previous = identities.find(node.id);
            if (previous != identities.end() && (node.origin != NodeOrigin::original || !Same(previous->second, node)))
                return reject("unit form shared identity crosses owners or versions");
            identities.emplace(node.id, node);
            if (++total > 16384 || identities.size() > 4096) return reject("unit form aggregate node budget");
        }
        for (const auto& entry : owner.nodes)
            if (entry.second.target && !owner.nodes.count(entry.second.target))
                return reject("unit form directed graph is not closed");
        for (const auto root : candidate.roots) {
            const auto found = owner.nodes.find(root);
            if (!Id(root) || found == owner.nodes.end() || found->second.origin != NodeOrigin::owned ||
                !authority.entry(candidate.owner, root) || !result->roots_.emplace(root, candidate.owner).second)
                return reject("unit form inventory root is not authorized or repeats");
        }
        if (result->roots_.size() > 4096) return reject("unit form aggregate root budget");
        for (const auto& family : candidate.families) {
            if (std::find(candidate.roots.begin(), candidate.roots.end(), family.root) == candidate.roots.end() ||
                family.routes.empty() || family.routes.size() > 256 || owner.families.count(family.root) ||
                !authority.routes(candidate.owner, family))
                return reject("conditional unit form family is not authorized or repeats");
            std::set<std::tuple<std::uint32_t, FormEventKind, std::uint32_t>> inputs;
            for (const auto& route : family.routes) {
                const auto key = route.event.kind == FormEventKind::elapsed_in_form ? 0 : route.event.value;
                if (route.from == route.to || !owner.nodes.count(route.from) || !owner.nodes.count(route.to) ||
                    !ValidEvent(route.event) || !inputs.emplace(route.from, route.event.kind, key).second)
                    return reject("conditional unit form edge is unbound or ambiguous");
                const auto crossesRoot = [&](std::uint32_t node) {
                    return node != family.root &&
                           std::find(candidate.roots.begin(), candidate.roots.end(), node) != candidate.roots.end();
                };
                if (crossesRoot(route.from) || crossesRoot(route.to))
                    return reject("conditional unit form edge crosses inventory roots");
            }
            std::set<std::uint32_t> reachable{family.root};
            std::size_t previous = 0;
            while (reachable.size() != previous) {
                previous = reachable.size();
                for (const auto& route : family.routes)
                    if (reachable.count(route.from)) reachable.insert(route.to);
            }
            if (reachable.size() > 64 || std::any_of(family.routes.begin(), family.routes.end(),
                    [&](const auto& route){ return !reachable.count(route.from); }))
                return reject("conditional unit form edge is unreachable or exceeds the family budget");
            owner.families.emplace(family.root, family.routes);
        }
        result->owners_.emplace(candidate.owner, std::move(owner));
    }
    return result;
}

const GraphNode* GraphBindings::inspectNode(std::uint32_t root, std::uint32_t id) const {
    const auto entry = roots_.find(root);if (entry == roots_.end()) return nullptr;
    const auto& nodes = owners_.at(entry->second).nodes;
    const auto found = nodes.find(id);return found == nodes.end() ? nullptr : &found->second;
}

const GraphNode* GraphBindings::resolveTarget(std::uint32_t root, std::uint32_t current, std::uint32_t target,
                                               FormEvent observed) const {
    return evaluate(root, current, target, observed).resolution == EdgeResolution::allowed
        ? inspectNode(root, target) : nullptr;
}

const std::vector<FormRoute>* GraphBindings::eventRoutes(std::uint32_t root) const {
    const auto entry = roots_.find(root);
    if (entry == roots_.end()) return nullptr;
    const auto& families = owners_.at(entry->second).families;
    const auto found = families.find(root);
    return found == families.end() ? nullptr : &found->second;
}

EdgeResult GraphBindings::evaluate(std::uint32_t root, std::uint32_t current, std::uint32_t target,
                                   FormEvent observed) const {
    const auto entry = roots_.find(root);
    if (entry == roots_.end()) return {EdgeResolution::unmanaged_root, ""};
    if (!Id(current) || !Id(target)) return {EdgeResolution::rejected, "unit form requested ID is outside the native domain"};
    const auto& owner = owners_.at(entry->second);
    if (const auto family = owner.families.find(root); family != owner.families.end()) {
        for (const auto& route : family->second) {
            if (route.from != current || route.to != target || route.event.kind != observed.kind) continue;
            const bool matches = observed.kind == FormEventKind::elapsed_in_form
                ? observed.value >= route.event.value : observed.value == route.event.value;
            if (matches) return {EdgeResolution::allowed, ""};
        }
        return {EdgeResolution::rejected, "conditional unit form event does not authorize the requested edge"};
    }
    if (observed.kind != FormEventKind::manual || observed.value != 0)
        return {EdgeResolution::rejected, "unit form graph has no conditional routes"};
    const auto& nodes = owner.nodes;
    auto cursor = root;
    // A deterministic closed graph either terminates or repeats within its
    // node count. Keep the packet-time query bounded and allocation-free.
    for (std::size_t step = 0; cursor && step < nodes.size(); ++step) {
        const auto& actual = nodes.at(cursor);
        if (cursor == current) {
            if (!actual.target || actual.target != target)
                return {EdgeResolution::rejected, "unit form request is not the recorded directed edge"};
            if (current == target)
                return {EdgeResolution::rejected, "same-ID form changes require a separate native behavior profile"};
            return {EdgeResolution::allowed, ""};
        }
        cursor = actual.target;
    }
    return {EdgeResolution::rejected, "unit form current node is not reachable from the inventory root"};
}
} // namespace sdgo::unit_forms
