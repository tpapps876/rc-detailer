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
        case ElementKind::Pad: return "Pad";
        case ElementKind::Column: return "Column";
        case ElementKind::Wall: return "Wall";
        case ElementKind::Beam: return "Beam";
        case ElementKind::Slab: return "Slab";
    }
    return "?";
}

PourKind defaultPourKind(ElementKind k) {
    switch (k) {
        case ElementKind::Foundation:
        case ElementKind::Pad: return PourKind::Foundation;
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

const char* toString(CastInType t) {
    switch (t) {
        case CastInType::BasePlate: return "BasePlate";
        case CastInType::HoldingDownBolt: return "HoldingDownBolt";
        case CastInType::Anchor: return "Anchor";
        case CastInType::Sleeve: return "Sleeve";
        case CastInType::Duct: return "Duct";
        case CastInType::Other: return "Other";
    }
    return "?";
}

const char* toString(ZoneMode m) { return m == ZoneMode::Add ? "add" : "replace"; }

const char* toString(Discipline d) {
    switch (d) {
        case Discipline::Mep: return "MEP";
        case Discipline::Steel: return "Steel";
        case Discipline::Precast: return "Precast";
        case Discipline::Other: return "Other";
    }
    return "?";
}

const char* toString(BarEdit e) {
    switch (e) {
        case BarEdit::Remove: return "remove";
        case BarEdit::Move: return "move";
        case BarEdit::Diameter: return "diameter";
    }
    return "?";
}

const char* toString(FindingStatus s) {
    switch (s) {
        case FindingStatus::None: return "";
        case FindingStatus::New: return "new";
        case FindingStatus::Active: return "active";
        case FindingStatus::Resolved: return "resolved";
    }
    return "";
}

const char* toString(Severity s) {
    switch (s) {
        case Severity::Info: return "INFO";
        case Severity::Warning: return "WARNING";
        case Severity::Error: return "ERROR";
    }
    return "?";
}

}  // namespace rcd
