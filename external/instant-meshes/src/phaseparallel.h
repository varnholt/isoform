// Isoform: runs the colour phases of the field solvers, and loops whose iterations write only their own items,
// on several threads, with the same result as the serial loops.
//
// The graph colouring mostly puts no two linked vertices into the same phase. Such a free vertex only reads
// vertices of other phases, so it gets the same value whichever thread solves it, and no other vertex of its
// phase reads it. The few vertices with a link inside their own phase (the colouring only looks at the links of
// the vertex it colours, and links are not always symmetric) keep their serial order. The result is the same
// as the serial loop, bit for bit.
#pragma once

#include "adjacency.h"

#include <tbb/tbb.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <vector>

/// \brief runs body(begin, end) over [0, count) in chunks of grain items on a shared pool of threads; waits for all
void parallel_chunks(uint32_t count, uint32_t grain, const std::function<void(uint32_t, uint32_t)> &body);

/// \brief one phase split into vertices that may run in any order and vertices that must keep their order
struct PhaseSplit {
    std::vector<uint32_t> free;
    std::vector<uint32_t> linked;
};

/// \brief splits every phase: a vertex is linked when it links to, or is linked from, a vertex of its own phase
std::vector<PhaseSplit> split_phases(const AdjacencyMatrix &adj, const std::vector<std::vector<uint32_t>> &phases, uint32_t size);

/// \brief parallel_for over [0, count) for loops whose iterations write only their own items
template <typename Body> void parallel_blocks(uint32_t count, uint32_t grain, const Body &body) {
    parallel_chunks(count, grain, [&](uint32_t begin, uint32_t end) { body(tbb::blocked_range<uint32_t>(begin, end)); });
}

/// \brief std::stable_sort on several threads: a stable sort has exactly one result, so it equals the serial one
template <typename Value, typename Compare> void parallel_stable_sort(Value *first, Value *last, const Compare &compare) {
    const size_t count = static_cast<size_t>(last - first);
    constexpr size_t pieces = 16, smallest = 1u << 15;
    if (count < smallest * 2) {
        std::stable_sort(first, last, compare);
        return;
    }
    std::vector<size_t> bounds(pieces + 1);
    for (size_t k = 0; k <= pieces; ++k)
        bounds[k] = count * k / pieces;
    parallel_chunks((uint32_t) pieces, 1, [&](uint32_t begin, uint32_t end) {
        for (uint32_t k = begin; k < end; ++k)
            std::stable_sort(first + bounds[k], first + bounds[k + 1], compare);
    });
    std::vector<Value> buffer(count);
    Value *from = first, *to = buffer.data();
    for (size_t width = 1; width < pieces; width *= 2) {
        const auto pairs = (uint32_t) ((pieces + 2 * width - 1) / (2 * width));
        parallel_chunks(pairs, 1, [&](uint32_t begin, uint32_t end) {
            for (uint32_t p = begin; p < end; ++p) {
                const size_t a = bounds[std::min(pieces, p * 2 * width)], b = bounds[std::min(pieces, p * 2 * width + width)],
                             c = bounds[std::min(pieces, p * 2 * width + 2 * width)];
                std::merge(from + a, from + b, from + b, from + c, to + a, compare);
            }
        });
        std::swap(from, to);
    }
    if (from != first)
        std::copy(from, from + count, first);
}

/// \brief runs solve over the free vertices of a phase on several threads, then over its linked vertices in order;
/// solve takes a range of positions in *phase
template <typename Solve>
void solve_phase(const PhaseSplit &split, const std::vector<uint32_t> *&phase, uint32_t grain, const Solve &solve) {
    phase = &split.free;
    parallel_blocks((uint32_t) split.free.size(), grain, solve);
    phase = &split.linked;
    solve(tbb::blocked_range<uint32_t>(0u, (uint32_t) split.linked.size()));
}
