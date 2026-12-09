#pragma once

// Based on sortedDiff from VS Code (MIT); see algorithms/licenses/vscode-MIT.txt.
// Upstream: microsoft/vscode@c3caba203c10911d92bfb98b50b3cd8aa875d30f,
// src/vs/base/common/arrays.ts. The C++ port emits original-coordinate spans
// without allocating or copying elements.

#include <cstddef>
#include <functional>
#include <span>

namespace widetree::algorithms {

struct SortedSplice {
    std::size_t before_offset;
    std::size_t before_count;
    std::size_t after_offset;
    std::size_t after_count;

    constexpr bool operator==(const SortedSplice&) const = default;
};

// Both sequences must already be sorted by less. Equivalent keys are matched
// one-to-one in order; payload edits on equivalent keys are not reported.
// Offsets refer to the original inputs, not a partially updated sequence.
// Linear comparisons, constant auxiliary space. The visitor owns any storage.
template<class Before, std::size_t N, class After, std::size_t M,
         class Emit, class Less = std::less<>>
constexpr void sorted_splices(std::span<Before, N> before, std::span<After, M> after,
                              Emit&& emit, Less less = {}) {
    std::size_t i = 0, j = 0, start_i = 0, start_j = 0;
    while (i != before.size() && j != after.size()) {
        if (std::invoke(less, before[i], after[j])) {
            ++i;
        } else if (std::invoke(less, after[j], before[i])) {
            ++j;
        } else {
            if (start_i != i || start_j != j) {
                std::invoke(emit, SortedSplice{start_i, i - start_i, start_j, j - start_j});
            }
            start_i = ++i;
            start_j = ++j;
        }
    }
    if (start_i != before.size() || start_j != after.size()) {
        std::invoke(emit, SortedSplice{
            start_i, before.size() - start_i, start_j, after.size() - start_j});
    }
}

} // namespace widetree::algorithms
