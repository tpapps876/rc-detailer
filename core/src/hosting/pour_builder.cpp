#include "rcd/hosting/pour_builder.hpp"

#include <algorithm>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>

namespace rcd::hosting {
namespace {

int horizontalness(PourKind k) {
    switch (k) {
        case PourKind::Vertical: return 0;
        case PourKind::Horizontal: return 1;
        case PourKind::Foundation: return 2;
    }
    return 0;
}

bool boxesOverlap(const Box3& a, const Box3& b) {
    return a.min.x < b.max.x && a.max.x > b.min.x && a.min.y < b.max.y && a.max.y > b.min.y &&
           a.min.z < b.max.z && a.max.z > b.min.z;
}

}  // namespace

PourBuilder::PourBuilder(const std::vector<ConcreteElement>& elements) {
    for (const auto& e : elements) {
        if (!e.box.valid()) throw std::invalid_argument("Element " + e.id + " has an invalid box");
        requireNew(e.id);
        pours_.push_back({e.id, e.id, 0, defaultPourKind(e.kind), Solid({e.box}), {e.id}});
    }
}

const Pour& PourBuilder::combine(const std::vector<std::string>& ids, const std::string& newId,
                                 std::optional<PourKind> kind) {
    if (ids.empty()) throw std::invalid_argument("combine() needs at least one pour");
    for (const auto& id : ids) find(id);  // validate all before changing anything
    if (std::find(ids.begin(), ids.end(), newId) == ids.end()) requireNew(newId);

    Pour merged{newId, newId, 0, PourKind::Vertical, {}, {}};
    int best = -1;
    for (const auto& id : ids) {
        const Pour& p = find(id);
        merged.solid.add(p.solid);
        merged.sourceElements.insert(merged.sourceElements.end(), p.sourceElements.begin(),
                                     p.sourceElements.end());
        if (horizontalness(p.kind) > best) {
            best = horizontalness(p.kind);
            merged.kind = p.kind;
        }
    }
    if (kind) merged.kind = *kind;

    std::erase_if(pours_, [&](const Pour& p) {
        return std::find(ids.begin(), ids.end(), p.id) != ids.end();
    });
    pours_.push_back(std::move(merged));
    return pours_.back();
}

std::pair<std::string, std::string> PourBuilder::split(const std::string& id, BreakPlane plane,
                                                       const std::string& lowId, const std::string& highId) {
    const Pour src = find(id);  // copy: we erase it below
    if (lowId == highId) throw std::invalid_argument("split() needs two different ids");
    for (const auto& n : {lowId, highId})
        if (n != id) requireNew(n);

    auto [lo, hi] = src.solid.split(plane);
    if (lo.empty() || hi.empty())
        throw std::invalid_argument("Break plane does not cut pour " + id);

    std::erase_if(pours_, [&](const Pour& p) { return p.id == id; });
    pours_.push_back({lowId, lowId, 0, src.kind, std::move(lo), src.sourceElements});
    pours_.push_back({highId, highId, 0, src.kind, std::move(hi), src.sourceElements});
    return {lowId, highId};
}

void PourBuilder::apply(const PourOp& op) {
    std::visit(
        [this](const auto& o) {
            using T = std::decay_t<decltype(o)>;
            if constexpr (std::is_same_v<T, SplitOp>) split(o.pour, o.plane, o.low, o.high);
            else if constexpr (std::is_same_v<T, CombineOp>) combine(o.pours, o.id, o.kind);
            else if constexpr (std::is_same_v<T, RenameOp>) rename(o.pour, o.name);
            else if constexpr (std::is_same_v<T, SequenceOp>) setSequence(o.pour, o.sequence);
            else if constexpr (std::is_same_v<T, KindOp>) setKind(o.pour, o.kind);
        },
        op);
}

std::vector<Pour> buildPours(const std::vector<ConcreteElement>& elements, const std::vector<PourOp>& recipe) {
    PourBuilder pb(elements);
    for (const auto& op : recipe) pb.apply(op);
    return pb.build();
}

void PourBuilder::rename(const std::string& id, const std::string& name) { find(id).name = name; }
void PourBuilder::setSequence(const std::string& id, int sequence) { find(id).sequence = sequence; }
void PourBuilder::setKind(const std::string& id, PourKind kind) { find(id).kind = kind; }

const Pour& PourBuilder::get(const std::string& id) const {
    const auto it = std::find_if(pours_.begin(), pours_.end(), [&](const Pour& p) { return p.id == id; });
    if (it == pours_.end()) throw std::invalid_argument("Unknown pour: " + id);
    return *it;
}

bool PourBuilder::contains(const std::string& id) const {
    return std::any_of(pours_.begin(), pours_.end(), [&](const Pour& p) { return p.id == id; });
}

std::vector<Pour> PourBuilder::build() const {
    std::vector<Pour> out = pours_;
    int next = 0;
    for (const auto& p : out) next = std::max(next, p.sequence);
    for (auto& p : out)
        if (p.sequence == 0) p.sequence = ++next;
    std::stable_sort(out.begin(), out.end(),
                     [](const Pour& a, const Pour& b) { return a.sequence < b.sequence; });
    return out;
}

std::vector<Issue> PourBuilder::overlaps() const {
    const auto pours = build();
    std::vector<Issue> issues;
    for (size_t i = 0; i < pours.size(); ++i)
        for (size_t j = i + 1; j < pours.size(); ++j) {
            const bool hit = std::any_of(pours[i].solid.boxes().begin(), pours[i].solid.boxes().end(),
                                         [&](const Box3& a) {
                                             return std::any_of(pours[j].solid.boxes().begin(),
                                                                pours[j].solid.boxes().end(),
                                                                [&](const Box3& b) { return boxesOverlap(a, b); });
                                         });
            if (hit)
                issues.push_back({Severity::Info, "",
                                  "Pours " + pours[i].id + " and " + pours[j].id +
                                      " overlap; the shared concrete is cast with " + pours[i].id +
                                      " (earlier)"});
        }
    return issues;
}

Pour& PourBuilder::find(const std::string& id) {
    return const_cast<Pour&>(std::as_const(*this).get(id));  // non-const object: safe
}

void PourBuilder::requireNew(const std::string& id) const {
    if (contains(id)) throw std::invalid_argument("Pour id already used: " + id);
}

}  // namespace rcd::hosting
