#pragma once

#include "sdgo/unit_catalog_format.h"
#include "sdgo/unit_form_graph_format.h"

namespace sdgo::unit_forms {
namespace client_graph {
// Client content describes which local records can present a transition.
// The server still installs independent authority and decides each request.
class CatalogAuthority final : public GraphAuthority {
public:
    CatalogAuthority(const unit_catalog::Catalog& catalog, const std::vector<GraphOwner>& owners)
        : catalog_(catalog) {
        for (const auto& owner : owners) owners_.emplace(owner.owner, &owner);
    }

    std::string revision(const std::string& owner) const override {
        const auto found = owners_.find(owner);
        return found == owners_.end() ? "" : found->second->revisionSha256;
    }

    bool entry(const std::string& owner, std::uint32_t root) const override {
        const auto found = owners_.find(owner);
        if (found == owners_.end()) return false;
        const auto& roots = found->second->roots;
        return std::find(roots.begin(), roots.end(), root) != roots.end();
    }

    bool unit(const std::string&, const GraphNode& node) const override {
        const auto index = catalog_.Find(node.id);
        if (index == catalog_.records.size()) return false;
        const auto& record = catalog_.records[index];
        return record.kind == 2 && record.bytes.size() == unit_catalog::ExpectedBytes(2) &&
            unit_catalog::U32(record.bytes.data() + 0x13c) == node.target &&
            scripts::Sha256(record.bytes) == node.clientSha256;
    }

    bool routes(const std::string& owner, const FamilyRoutes& family) const override {
        return entry(owner, family.root);
    }

private:
    const unit_catalog::Catalog& catalog_;
    std::map<std::string, const GraphOwner*> owners_;
};
} // namespace client_graph

inline std::shared_ptr<const GraphBindings> BindClientFormCatalog(
    const std::vector<std::uint8_t>& bytes, const unit_catalog::Catalog& catalog, std::string& error) {
    try {
        const auto parsed = graph_format::ReadCandidate(bytes);
        if (!parsed.conditional || std::none_of(parsed.owners.begin(), parsed.owners.end(),
                [](const GraphOwner& owner) { return !owner.families.empty(); })) {
            error = "client form graph must declare at least one conditional family";
            return {};
        }
        const client_graph::CatalogAuthority local(catalog, parsed.owners);
        return GraphBindings::Build(parsed.owners, local, error);
    } catch (const std::exception& exception) {
        error = exception.what();
        return {};
    }
}
} // namespace sdgo::unit_forms
