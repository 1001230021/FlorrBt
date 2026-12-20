#include "gameworld_internal.h"

using namespace gameworld_detail;

bool CGameWorld::ArePallidAggregatesConnected(const CEntity& first, const CEntity& second) const
{
    if (!dynamic_cast<const CPallidAggregateMob*>(&first) || !dynamic_cast<const CPallidAggregateMob*>(&second) ||
        first.GameWorld() != this || second.GameWorld() != this) return false;
    const auto root_of = [this](std::uint32_t id) {
        std::unordered_set<std::uint32_t> visited;
        while (visited.insert(id).second)
        {
            const auto parent = m_pallid_parent.find(id);
            if (parent == m_pallid_parent.end()) return id;
            id = parent->second;
        }
        return std::numeric_limits<std::uint32_t>::max();
    };
    return root_of(static_cast<std::uint32_t>(first.Id())) ==
           root_of(static_cast<std::uint32_t>(second.Id()));
}

bool CGameWorld::RestorePallidNetwork()
{
    m_pallid_parent.clear();
    m_pallid_edge_ids.clear();
    std::unordered_map<std::uint32_t, std::array<unsigned, 2>> child_counts;
    for (CChainEntity* edge : m_chains)
    {
        if (!edge || edge->IsMarkedForDes() || !edge->IsPallidNetworkEdge()) continue;
        auto* parent = dynamic_cast<CPallidAggregateMob*>(ResolveEntity(edge->FirstRef()));
        auto* child = dynamic_cast<CPallidAggregateMob*>(ResolveEntity(edge->SecondRef()));
        if (!parent || !child || parent == child || parent->Plane() != child->Plane())
        {
            edge->Break();
            continue;
        }
        const auto parent_id = static_cast<std::uint32_t>(parent->Id());
        const auto child_id = static_cast<std::uint32_t>(child->Id());
        if (m_pallid_parent.contains(child_id))
        {
            edge->Break();
            continue;
        }
        const int parent_level = GetLevel(parent->GetRarity());
        const int child_level = GetLevel(child->GetRarity());
        bool cycle = parent_id == child_id;
        auto ancestor = parent_id;
        std::unordered_set<std::uint32_t> visited;
        while (!cycle && visited.insert(ancestor).second)
        {
            if (ancestor == child_id) { cycle = true; break; }
            const auto it = m_pallid_parent.find(ancestor);
            if (it == m_pallid_parent.end()) break;
            ancestor = it->second;
        }
        if (cycle)
        {
            edge->Break();
            continue;
        }
        auto& counts = child_counts[parent_id];
        const unsigned child_kind = child_level < parent_level ? 0u : 1u;
        const unsigned limit = child_kind == 1u ? 1u :
            parent_level >= 10 ? 5u : parent_level >= 8 ? 4u : parent_level >= 6 ? 3u : 2u;
        if (++counts[child_kind] > limit)
        {
            edge->Break();
            continue;
        }
        m_pallid_parent[child_id] = parent_id;
        m_pallid_edge_ids[child_id] = edge->GetHandle();
    }
    return true;
}

// Equal-rank edges form paths: one parent and at most one equal child.
// Partition from the head so an interior entity ID cannot split a valid quintet.
static void PlanAggregateFusions(const std::unordered_map<std::uint32_t, CPallidAggregateMob*>& nodes,
                                 const auto& chains)
{
    std::unordered_map<std::uint32_t, CChainEntity*> next;
    std::unordered_set<std::uint32_t> incoming;
    for (const auto& [id, mob] : nodes)
    {
        mob->fusion_group = 0;
        mob->fusion_progress = 0.f;
    }
    for (auto* edge : chains)
    {
        if (!edge || edge->IsMarkedForDes() || !edge->IsPallidNetworkEdge() || edge->NetworkAge() < 5.f) continue;
        const auto a = static_cast<std::uint32_t>(edge->FirstRef().id);
        const auto b = static_cast<std::uint32_t>(edge->SecondRef().id);
        if (!nodes.contains(a) || !nodes.contains(b)) continue;
        const auto rarity = nodes.at(a)->GetRarity();
        if (rarity == ERarity::Primordial || rarity == ERarity::Expensive ||
            rarity != nodes.at(b)->GetRarity()) continue;
        next[a] = edge;
        incoming.insert(b);
    }
    for (const auto& [head, edge] : next)
    {
        if (incoming.contains(head)) continue;
        auto id = head;
        for (;;)
        {
            std::array<CPallidAggregateMob*, 5> group{};
            float age = 7.f;
            group[0] = nodes.at(id);
            for (unsigned i = 1; i < group.size() && next.contains(id); ++i)
            {
                auto* link = next.at(id);
                age = std::min(age, link->NetworkAge());
                id = static_cast<std::uint32_t>(link->SecondRef().id);
                group[i] = nodes.at(id);
            }
            if (!group.back()) break;
            for (auto* member : group)
            {
                member->fusion_group = 1ull + id;
                member->fusion_progress = (age - 5.f) * .5f;
            }
            if (!next.contains(id)) break;
            id = static_cast<std::uint32_t>(next.at(id)->SecondRef().id);
        }
    }
}

void CGameWorld::UpdatePallidAggregateNetworks(float dt)
{
    RestorePallidNetwork();
    std::unordered_map<std::uint32_t, CPallidAggregateMob*> nodes;
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> adjacency;
    for (CEntity* entity : m_live_entities)
        if (auto* aggregate = dynamic_cast<CPallidAggregateMob*>(entity);
            aggregate && !aggregate->IsDead() && !aggregate->IsMarkedForDes())
            nodes.emplace(static_cast<std::uint32_t>(aggregate->Id()), aggregate);
    PlanAggregateFusions(nodes, m_chains);
    for (const auto& [child, parent] : m_pallid_parent)
    {
        adjacency[child].push_back(parent);
        adjacency[parent].push_back(child);
    }

    std::unordered_set<std::uint32_t> visited;
    for (const auto& [start, aggregate] : nodes)
    {
        (void)aggregate;
        if (!visited.insert(start).second) continue;
        std::vector<std::uint32_t> component;
        std::vector<std::uint32_t> pending{start};
        while (!pending.empty())
        {
            const auto id = pending.back();
            pending.pop_back();
            component.push_back(id);
            for (const auto neighbor : adjacency[id])
                if (nodes.contains(neighbor) && visited.insert(neighbor).second) pending.push_back(neighbor);
        }

        auto* highest = nodes.at(component.front());
        for (const auto id : component)
            if (GetRaritySortRank(nodes.at(id)->GetRarity()) > GetRaritySortRank(highest->GetRarity()) ||
                (nodes.at(id)->GetRarity() == highest->GetRarity() && nodes.at(id)->Id() < highest->Id()))
                highest = nodes.at(id);

        const float horizon = std::max(0.f, highest->GetFinalStats()->horizon);
        highest->TargetRefresh() -= dt;
        if (highest->TargetRefresh() > 0.f && highest->HasNetworkTarget())
        {
            for (const auto id : component) nodes.at(id)->SetNetworkTarget(highest->NetworkTarget(), true);
            continue;
        }
        highest->TargetRefresh() = .5f;
        struct Cluster { double score = 0, x = 0, y = 0; };
        std::array<Cluster, 25> clusters{};
        double weight_sum = 0.0;
        double target_x = 0.0;
        double target_y = 0.0;
        if (horizon > 0.f)
            ForEachEntityInEdgeRange(highest->Pos(), horizon, [&](CEntity* candidate) {
                auto* flower = dynamic_cast<CFlower*>(candidate);
                if (!flower || flower->IsDead() || flower->IsMarkedForDes() ||
                    flower->Plane() != highest->Plane() ||
                    flower->Detachment().phase == EDetachmentPhase::Aggregate ||
                    CheckTeam(flower->Team(), highest->Team())) return;
                const double distance_sq = DistanceSq(highest->Pos(), flower->Pos());
                const double normalized = std::sqrt(distance_sq) / horizon;
                const double weight = 1.0 / (1.0 + 9.0 * normalized * normalized);
                const auto offset = flower->Pos() - highest->Pos();
                const auto cell = [horizon](float d) {
                    return std::clamp(static_cast<int>(2.5f + 2.5f * d / horizon), 0, 4);
                };
                auto& group = clusters[cell(offset.x) + 5 * cell(offset.y)];
                group.x += flower->Pos().x * weight;
                group.y += flower->Pos().y * weight;
                group.score += weight;
            });
        for (const auto& group : clusters)
            if (group.score > weight_sum)
            {
                weight_sum = group.score;
                target_x = group.x;
                target_y = group.y;
            }
        const bool has_target = weight_sum > 0.0;
        const florrbt::Vector2f shared_target = has_target
            ? florrbt::Vector2f{static_cast<float>(target_x / weight_sum), static_cast<float>(target_y / weight_sum)}
            : florrbt::Vector2f{};
        for (const auto id : component) nodes.at(id)->SetNetworkTarget(shared_target, has_target);
    }

    std::unordered_map<std::uint32_t, std::uint32_t> roots;
    float maximum_horizon = 0.f;
    for (const auto& [aggregate_id, aggregate] : nodes)
    {
        auto id = aggregate_id;
        std::unordered_set<std::uint32_t> path;
        while (m_pallid_parent.contains(id) && path.insert(id).second) id = m_pallid_parent.at(id);
        aggregate->attraction_budget = game_config::WorldUnits(40.f) * std::max(0.f, dt);
        roots[aggregate_id] = id;
        maximum_horizon = std::max(maximum_horizon, std::max(0.f, aggregate->GetFinalStats()->horizon));
    }
    for (const auto& [id, first] : nodes)
        ForEachEntityInEdgeRange(first->Pos(), maximum_horizon, [&](CEntity* candidate) {
            auto* second = dynamic_cast<CPallidAggregateMob*>(candidate);
            if (!second || second->Id() <= first->Id() || second->IsDead() || second->IsMarkedForDes() ||
                roots[id] == roots[static_cast<std::uint32_t>(second->Id())]) return;
            const auto delta = second->Pos() - first->Pos();
            const float distance = Length(delta);
            const float reach = std::max(first->GetFinalStats()->horizon, second->GetFinalStats()->horizon);
            if (!(distance > game_config::entity_collision_epsilon) || distance >= reach) return;
            const float impulse = std::min(game_config::WorldUnits(20.f) * std::max(0.f, dt),
                game_config::WorldUnits(20.f) * std::max(0.f, dt) * (reach - distance) / reach);
            first->Attract(delta, impulse);
            second->Attract(-delta, impulse);
        });
}

void CGameWorld::ProcessPallidAggregateFusions(float)
{
    RestorePallidNetwork();
    std::unordered_map<std::uint32_t, CPallidAggregateMob*> nodes;
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> adjacency;
    for (CEntity* entity : m_live_entities)
        if (auto* aggregate = dynamic_cast<CPallidAggregateMob*>(entity);
            aggregate && !aggregate->IsDead() && !aggregate->IsMarkedForDes())
            nodes.emplace(static_cast<std::uint32_t>(aggregate->Id()), aggregate);
    PlanAggregateFusions(nodes, m_chains);
    for (CChainEntity* edge : m_chains)
    {
        if (!edge || edge->IsMarkedForDes() || !edge->IsPallidNetworkEdge() || edge->NetworkAge() < 7.f) continue;
        const auto parent = static_cast<std::uint32_t>(edge->FirstRef().id);
        const auto child = static_cast<std::uint32_t>(edge->SecondRef().id);
        if (!nodes.contains(parent) || !nodes.contains(child) ||
            !nodes.at(parent)->fusion_group ||
            nodes.at(parent)->fusion_group != nodes.at(child)->fusion_group) continue;
        const float join_distance = std::max(1.f, (nodes.at(parent)->Radius() + nodes.at(child)->Radius()) * .15f);
        if (DistanceSq(nodes.at(parent)->Pos(), nodes.at(child)->Pos()) > join_distance * join_distance) continue;
        adjacency[parent].push_back(child);
        adjacency[child].push_back(parent);
    }
    for (auto& [id, neighbors] : adjacency)
    { (void)id; std::sort(neighbors.begin(), neighbors.end()); }

    const auto next_rarity = [](ERarity rarity) -> std::optional<ERarity> {
        switch (rarity)
        {
        case ERarity::Common: return ERarity::Unusual;
        case ERarity::Unusual: return ERarity::Rare;
        case ERarity::Rare: return ERarity::Epic;
        case ERarity::Epic: return ERarity::Legendary;
        case ERarity::Legendary: return ERarity::Mythic;
        case ERarity::Mythic: return ERarity::Ultra;
        case ERarity::Ultra: return ERarity::Super;
        case ERarity::Super: return ERarity::Eternal;
        case ERarity::Eternal:
        case ERarity::Unique: return ERarity::Primordial;
        default: return std::nullopt;
        }
    };
    std::vector<std::uint32_t> ids;
    for (const auto& [id, aggregate] : nodes) { (void)aggregate; ids.push_back(id); }
    std::sort(ids.begin(), ids.end());
    std::unordered_set<std::uint32_t> visited;
    for (const auto start : ids)
    {
        if (!visited.insert(start).second || !adjacency.contains(start)) continue;
        std::vector<std::uint32_t> component;
        std::vector<std::uint32_t> pending{start};
        while (!pending.empty())
        {
            const auto id = pending.back(); pending.pop_back(); component.push_back(id);
            for (const auto neighbor : adjacency[id])
                if (visited.insert(neighbor).second) pending.push_back(neighbor);
        }
        if (component.size() < 5) continue;
        component.resize(5);
        const ERarity consumed_rarity = nodes.at(component.front())->GetRarity();
        if (std::any_of(component.begin(), component.end(), [&](auto id) {
                return nodes.at(id)->GetRarity() != consumed_rarity;
            })) continue;
        const auto result_rarity = next_rarity(consumed_rarity);
        if (!result_rarity) continue;

        std::unordered_set<std::uint32_t> selected(component.begin(), component.end());
        std::vector<CChainEntity*> boundary_edges;
        unsigned incoming_edges = 0, lower_children = 0, upper_children = 0;
        std::vector<std::uint32_t> external_parents;
        for (CChainEntity* edge : m_chains)
        {
            if (!edge || edge->IsMarkedForDes() || !edge->IsPallidNetworkEdge()) continue;
            const auto parent = static_cast<std::uint32_t>(edge->FirstRef().id);
            const auto child = static_cast<std::uint32_t>(edge->SecondRef().id);
            const bool parent_selected = selected.contains(parent), child_selected = selected.contains(child);
            if (parent_selected == child_selected) continue;
            boundary_edges.push_back(edge);
            if (!parent_selected)
            {
                ++incoming_edges;
                external_parents.push_back(parent);
            }
            else
            {
                const auto child_node = nodes.find(child);
                if (child_node == nodes.end()) { upper_children = 99; break; }
                if (GetLevel(child_node->second->GetRarity()) < GetLevel(*result_rarity)) ++lower_children;
                else ++upper_children;
            }
        }
        const auto child_capacity = [](int level) {
            return level >= 10 ? 5 : level >= 8 ? 4 : level >= 6 ? 3 : 2;
        };
        const int result_level = GetLevel(*result_rarity);
        bool valid_boundaries = incoming_edges <= 1 &&
            lower_children <= static_cast<unsigned>(child_capacity(result_level)) && upper_children <= 1;
        for (const auto parent : external_parents)
        {
            const auto parent_node = nodes.find(parent);
            if (parent_node == nodes.end()) { valid_boundaries = false; break; }
            const int parent_level = GetLevel(parent_node->second->GetRarity());
            unsigned lower_siblings = 0, upper_siblings = 0;
            for (const auto& [child, sibling_parent] : m_pallid_parent)
            {
                if (sibling_parent != parent || selected.contains(child) || !nodes.contains(child)) continue;
                if (GetLevel(nodes.at(child)->GetRarity()) < parent_level) ++lower_siblings;
                else ++upper_siblings;
            }
            if (result_level < parent_level)
                valid_boundaries &= lower_siblings < static_cast<unsigned>(child_capacity(parent_level));
            else
                valid_boundaries &= upper_siblings < 1;
        }
        if (!valid_boundaries) continue;

        florrbt::Vector2f position{};
        double remaining_health = 0.0;
        CPallidAggregateMob* echo_source = nodes.at(component.front());
        for (const auto id : component)
        {
            auto* aggregate = nodes.at(id);
            position += aggregate->Pos();
            remaining_health += aggregate->AggregateIntegrity();
            if (aggregate->AggregateIntegrity() > echo_source->AggregateIntegrity()) echo_source = aggregate;
        }
        position /= 5.f;
        auto replacement_entity = CreatePallidAggregate(*this, position, *result_rarity);
        auto* replacement_raw = dynamic_cast<CPallidAggregateMob*>(replacement_entity.get());
        if (!replacement_raw) continue;
        replacement_raw->CopyEchoFrom(*echo_source);
        auto* replacement = dynamic_cast<CPallidAggregateMob*>(InsertEntity(std::move(replacement_entity)));
        if (!replacement) continue;
        replacement->RestoreAggregateIntegrity(static_cast<float>(remaining_health / 5.0));
        nodes.emplace(static_cast<std::uint32_t>(replacement->Id()), replacement);

        for (CChainEntity* edge : m_chains)
        {
            if (!edge || edge->IsMarkedForDes() || !edge->IsPallidNetworkEdge()) continue;
            const auto parent = static_cast<std::uint32_t>(edge->FirstRef().id);
            const auto child = static_cast<std::uint32_t>(edge->SecondRef().id);
            const bool parent_selected = selected.contains(parent), child_selected = selected.contains(child);
            if (parent_selected && child_selected) edge->Break();
            else if (parent_selected || child_selected)
            {
                const auto old_id = parent_selected ? parent : child;
                edge->ConvertEndpoint(*nodes.at(old_id), *replacement);
                edge->RestoreNetworkState(0.f, edge->NetworkWidth());
            }
        }
        for (const auto id : component) nodes.at(id)->MarkForDestroy(EEntityRemovalReason::Transformed);
        RestorePallidNetwork();
    }
}

bool CGameWorld::TryConnectPallidAggregates(CMobBase& first_mob, CMobBase& second_mob)
{
    auto* first = dynamic_cast<CPallidAggregateMob*>(&first_mob);
    auto* second = dynamic_cast<CPallidAggregateMob*>(&second_mob);
    if (!first || !second || first == second || first->GameWorld() != this || second->GameWorld() != this ||
        first->IsDead() || second->IsDead() || first->IsMarkedForDes() || second->IsMarkedForDes() ||
        first->Plane() != second->Plane()) return false;

    RestorePallidNetwork();
    auto root_of = [this](std::uint32_t id) {
        std::unordered_set<std::uint32_t> visited;
        while (visited.insert(id).second)
        {
            const auto parent = m_pallid_parent.find(id);
            if (parent == m_pallid_parent.end()) return id;
            id = parent->second;
        }
        return std::numeric_limits<std::uint32_t>::max();
    };
    const auto first_id = static_cast<std::uint32_t>(first->Id());
    const auto second_id = static_cast<std::uint32_t>(second->Id());
    const auto first_root = root_of(first_id);
    const auto second_root = root_of(second_id);
    if (first_root == second_root || first_root == std::numeric_limits<std::uint32_t>::max() ||
        second_root == std::numeric_limits<std::uint32_t>::max()) return false;

    std::unordered_map<std::uint32_t, CPallidAggregateMob*> nodes;
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> children;
    for (CEntity* entity : m_live_entities)
        if (auto* aggregate = dynamic_cast<CPallidAggregateMob*>(entity);
            aggregate && !aggregate->IsDead() && !aggregate->IsMarkedForDes())
            nodes.emplace(static_cast<std::uint32_t>(aggregate->Id()), aggregate);
    for (const auto& [child, parent] : m_pallid_parent) children[parent].push_back(child);

    const auto lower_capacity = [](int level) {
        if (level >= 10) return 5;
        if (level >= 8) return 4;
        if (level >= 6) return 3;
        return 2;
    };
    const auto has_capacity = [&](std::uint32_t parent_id, std::uint32_t child_id) {
        const auto parent = nodes.find(parent_id);
        const auto child = nodes.find(child_id);
        if (parent == nodes.end() || child == nodes.end() || m_pallid_parent.contains(child_id)) return false;
        int lower_children = 0, equal_or_higher_children = 0;
        for (std::uint32_t existing_id : children[parent_id])
        {
            const auto existing = nodes.find(existing_id);
            if (existing == nodes.end()) continue;
            if (GetLevel(existing->second->GetRarity()) < GetLevel(parent->second->GetRarity())) ++lower_children;
            else ++equal_or_higher_children;
        }
        const int parent_level = GetLevel(parent->second->GetRarity());
        const int child_level = GetLevel(child->second->GetRarity());
        return child_level < parent_level ? lower_children < lower_capacity(parent_level)
                                         : equal_or_higher_children < 1;
    };

    auto collect_component = [&](std::uint32_t root) {
        std::vector<std::uint32_t> result;
        for (const auto& [id, aggregate] : nodes)
        {
            (void)aggregate;
            if (root_of(id) == root) result.push_back(id);
        }
        std::sort(result.begin(), result.end());
        return result;
    };
    const auto first_component = collect_component(first_root);
    const auto second_component = collect_component(second_root);

    // A lone aggregate can insert into the nearest valid position on a sorted chain.
    CPallidAggregateMob* inserted_node = nullptr;
    const std::vector<std::uint32_t>* other_component = nullptr;
    if (first_component.size() == 1) { inserted_node = first; other_component = &second_component; }
    if (second_component.size() == 1 &&
        (!inserted_node || second->Id() < inserted_node->Id()))
    { inserted_node = second; other_component = &first_component; }
    std::uint32_t split_parent = 0, split_child = 0;
    bool has_split = false;
    float split_distance = std::numeric_limits<float>::max();
    if (inserted_node && other_component)
        for (CChainEntity* candidate_edge : m_chains)
        {
            if (!candidate_edge || candidate_edge->IsMarkedForDes() || !candidate_edge->IsPallidNetworkEdge()) continue;
            const auto parent_id = static_cast<std::uint32_t>(candidate_edge->FirstRef().id);
            const auto child_id = static_cast<std::uint32_t>(candidate_edge->SecondRef().id);
            if (std::find(other_component->begin(), other_component->end(), parent_id) == other_component->end() ||
                std::find(other_component->begin(), other_component->end(), child_id) == other_component->end()) continue;
            const auto parent_node = nodes.find(parent_id), child_node = nodes.find(child_id);
            if (parent_node == nodes.end() || child_node == nodes.end()) continue;
            const float insert_level = GetRaritySortRank(inserted_node->GetRarity());
            const auto parent_rank = GetRaritySortRank(parent_node->second->GetRarity());
            const auto child_rank = GetRaritySortRank(child_node->second->GetRarity());
            if (insert_level <= std::min(parent_rank, child_rank) ||
                insert_level >= std::max(parent_rank, child_rank)) continue;
            // Replacing a child in the same capacity category costs no extra slot.
            const int level = GetLevel(parent_node->second->GetRarity());
            if ((GetLevel(inserted_node->GetRarity()) < level) != (GetLevel(child_node->second->GetRarity()) < level)
                && !has_capacity(parent_id, static_cast<std::uint32_t>(inserted_node->Id()))) continue;
            const float distance = DistanceSq(inserted_node->Pos(), parent_node->second->Pos()) +
                                   DistanceSq(inserted_node->Pos(), child_node->second->Pos());
            if (!has_split || distance < split_distance || (distance == split_distance && parent_id < split_parent))
            { has_split = true; split_distance = distance; split_parent = parent_id; split_child = child_id; }
        }
    if (has_split)
    {
        auto* parent = nodes.at(split_parent);
        auto* child = nodes.at(split_child);
        auto edge_it = m_pallid_edge_ids.find(split_child);
        auto* previous_edge = edge_it == m_pallid_edge_ids.end()
            ? nullptr : dynamic_cast<CChainEntity*>(ResolveEntity(edge_it->second));
        if (!previous_edge || previous_edge->IsMarkedForDes()) return false;
        const float width = 2.f * game_config::WorldUnits(19.f) *
            game_config::GetMobRadiusScaleForLevel(GetLevel(ERarity::Epic));
        auto parent_link = std::make_unique<CChainEntity>(this, *parent, *inserted_node, 0.f, 1.e9f, 0.f, nullptr, true);
        auto* upper_edge = dynamic_cast<CChainEntity*>(InsertEntity(std::move(parent_link)));
        if (!upper_edge) return false;
        auto child_link = std::make_unique<CChainEntity>(this, *inserted_node, *child, 0.f, 1.e9f, 0.f, nullptr, true);
        auto* lower_edge = dynamic_cast<CChainEntity*>(InsertEntity(std::move(child_link)));
        if (!lower_edge)
        {
            upper_edge->MarkForDestroy(EEntityRemovalReason::Expired);
            return false;
        }
        upper_edge->RestoreNetworkState(0.f, width);
        lower_edge->RestoreNetworkState(0.f, width);
        previous_edge->Break();
        const auto inserted_id = static_cast<std::uint32_t>(inserted_node->Id());
        m_pallid_parent[inserted_id] = split_parent;
        m_pallid_edge_ids[inserted_id] = upper_edge->GetHandle();
        m_pallid_parent[split_child] = inserted_id;
        m_pallid_edge_ids[split_child] = lower_edge->GetHandle();
        return true;
    }

    std::uint32_t selected_parent = 0, selected_child = 0;
    bool has_selected_edge = false;
    float best_distance = std::numeric_limits<float>::max();
    const auto consider = [&](const std::vector<std::uint32_t>& parents, std::uint32_t child) {
        for (std::uint32_t parent_id : parents)
        {
            if (!has_capacity(parent_id, child)) continue;
            const float distance = DistanceSq(nodes.at(parent_id)->Pos(), nodes.at(child)->Pos());
            if (!has_selected_edge || distance < best_distance ||
                (distance == best_distance && parent_id < selected_parent))
            {
                best_distance = distance;
                selected_parent = parent_id;
                selected_child = child;
                has_selected_edge = true;
            }
        }
    };
    consider(first_component, second_root);
    consider(second_component, first_root);
    if (!has_selected_edge) return false;

    auto* parent = nodes.at(selected_parent);
    auto* child = nodes.at(selected_child);
    const float frame_diameter = 2.f * game_config::WorldUnits(19.f) *
        game_config::GetMobRadiusScaleForLevel(GetLevel(ERarity::Epic));
    auto edge = std::make_unique<CChainEntity>(this, *parent, *child, 0.f, 1.e9f, 0.f, nullptr, true);
    auto* inserted = dynamic_cast<CChainEntity*>(InsertEntity(std::move(edge)));
    if (!inserted) return false;
    inserted->RestoreNetworkState(0.f, frame_diameter);
    m_pallid_parent[selected_child] = selected_parent;
    m_pallid_edge_ids[selected_child] = inserted->GetHandle();
    return true;
}
