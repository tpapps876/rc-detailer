#include "rcd/model.hpp"

namespace rcd {

const char* toString(PourKind k) {
    switch (k) {
        case PourKind::Foundation: return "Foundation";
        case PourKind::Vertical: return "Vertical";
        case PourKind::Horizontal: return "Horizontal";
    }
    return "?";
}

const char* toString(ElementKind k) {
    switch (k) {
        case ElementKind::Foundation: return "Foundation";
        case ElementKind::Column: return "Column";
        case ElementKind::Wall: return "Wall";
        case ElementKind::Beam: return "Beam";
        case ElementKind::Slab: return "Slab";
    }
    return "?";
}

PourKind defaultPourKind(ElementKind k) {
    switch (k) {
        case ElementKind::Foundation: return PourKind::Foundation;
        case ElementKind::Column:
        case ElementKind::Wall: return PourKind::Vertical;
        case ElementKind::Beam:
        case ElementKind::Slab: return PourKind::Horizontal;
    }
    return PourKind::Vertical;
}

const char* toString(BarRole r) {
    switch (r) {
        case BarRole::Main: return "main";
        case BarRole::Starter: return "starter";
        case BarRole::Link: return "link";
    }
    return "?";
}

const char* toString(Severity s) {
    switch (s) {
        case Severity::Info: return "INFO";
        case Severity::Warning: return "WARNING";
        case Severity::Error: return "ERROR";
    }
    return "?";
}

const Pour* Model::findPour(const std::string& id) const {
    for (const auto& p : pours)
        if (p.id == id) return &p;
    return nullptr;
}

}  // namespace rcd
