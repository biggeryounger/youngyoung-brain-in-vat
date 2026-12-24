#pragma once

#include "brain.hpp"

#include <array>
#include <optional>
#include <string_view>

namespace vat::desktop {

// Chinese display names shared by the dialogue prompt, the diagnostics panel
// and the answer parser. The index order matches vat::Concept.
constexpr std::array<std::string_view, conceptCount> conceptNames{
    "水", "冷", "向下", "安静", "里面", "光",
};

constexpr std::optional<unsigned> conceptIndex(std::string_view name) {
    for (unsigned i = 0; i < conceptNames.size(); ++i) {
        if (conceptNames[i] == name) return i;
    }
    return std::nullopt;
}

constexpr std::string_view conceptName(unsigned index) {
    return index < conceptNames.size() ? conceptNames[index] : "";
}

} // namespace vat::desktop
