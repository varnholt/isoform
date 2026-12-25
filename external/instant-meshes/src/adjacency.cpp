/*
    aabb.cpp -- functionality for creating adjacency matrices together with
                uniform or cotangent weights. Also contains data structures
                used to store integer variables.

    This file is part of the implementation of

        Instant Field-Aligned Meshes
        Wenzel Jakob, Daniele Panozzo, Marco Tarini, and Olga Sorkine-Hornung
        In ACM Transactions on Graphics (Proc. SIGGRAPH Asia 2015)

    All rights reserved. Use of this source code is governed by a
    BSD-style license that can be found in the LICENSE.txt file.
*/

#include "adjacency.h"
#include "dedge.h"
#include "meshstats.h"
#include "dset.h"
#include <set>
#include <map>

AdjacencyMatrix generate_adjacency_matrix_uniform(
    const MatrixXu &F, const VectorXu &V2E, const VectorXu &E2E,
    const VectorXb &nonManifold, const ProgressCallback &progress) {
    VectorXu neighborhoodSize(V2E.size() + 1);
    cout << "Generating adjacency matrix .. ";
    cout.flush();
    Timer<> timer;

    tbb::parallel_for(
        tbb::blocked_range<uint32_t>(0u, (uint32_t) V2E.size(), GRAIN_SIZE),
        [&](const tbb::blocked_range<uint32_t> &range) {
            for (uint32_t i = range.begin(); i != range.end(); ++i) {
                uint32_t edge = V2E[i], stop = edge;
                if (nonManifold[i] || edge == INVALID) {
                    neighborhoodSize[i+1] = 0;
                    continue;
                }
                uint32_t nNeighbors = 0;
                do {
                    uint32_t opp = E2E[edge];
                    if (opp == INVALID) {
                        nNeighbors += 2;
                        break;
                    }
                    edge = dedge_next_3(opp);
                    nNeighbors++;
                } while (edge != stop);
                neighborhoodSize[i+1] = nNeighbors;
            }
            SHOW_PROGRESS_RANGE(range, V2E.size(), "Generating adjacency matrix (1/2)");
        }
    );

    neighborhoodSize[0] = 0;
    for (uint32_t i=0; i<neighborhoodSize.size()-1; ++i)
        neighborhoodSize[i+1] += neighborhoodSize[i];

    AdjacencyMatrix adj = new Link*[V2E.size() + 1];
    uint32_t nLinks = neighborhoodSize[neighborhoodSize.size()-1];
    Link *links = new Link[nLinks];
    for (uint32_t i=0; i<neighborhoodSize.size(); ++i)
        adj[i] = links + neighborhoodSize[i];

    tbb::parallel_for(
        tbb::blocked_range<uint32_t>(0u, (uint32_t) V2E.size(), GRAIN_SIZE),
        [&](const tbb::blocked_range<uint32_t> &range) {
            for (uint32_t i = range.begin(); i != range.end(); ++i) {
                uint32_t edge = V2E[i], stop = edge;
                if (nonManifold[i] || edge == INVALID)
                    continue;
                Link *ptr = adj[i];

                int it = 0;
                do {
                    uint32_t base = edge % 3, f = edge / 3;
                    uint32_t opp = E2E[edge], next = dedge_next_3(opp);
                    if (it == 0)
                        *ptr++ = Link(F((base + 2)%3, f));
                    if (opp == INVALID || next != stop) {
                        *ptr++ = Link(F((base + 1)%3, f));
                        if (opp == INVALID)
                            break;
                    }
                    edge = next;
                    ++it;
                } while (edge != stop);
            }
            SHOW_PROGRESS_RANGE(range, V2E.size(), "Generating adjacency matrix (2/2)");
        }
    );

    cout << "done. (took " << timeString(timer.value()) << ")" << endl;

    return adj;
}

AdjacencyMatrix
generate_adjacency_matrix_cotan(const MatrixXu &F, const MatrixXf &V,
                                const VectorXu &V2E, const VectorXu &E2E,
                                const VectorXb &nonManifold,
                                const ProgressCallback &progress) {
    VectorXu neighborhoodSize(V2E.size() + 1);
    cout << "Computing cotangent Laplacian .. ";
    cout.flush();
    Timer<> timer;

    tbb::parallel_for(
        tbb::blocked_range<uint32_t>(0u, (uint32_t) V2E.size(), GRAIN_SIZE),
        [&](const tbb::blocked_range<uint32_t> &range) {
            for (uint32_t i = range.begin(); i != range.end(); ++i) {
                uint32_t edge = V2E[i], stop = edge;
                if (nonManifold[i] || edge == INVALID) {
                    neighborhoodSize[i+1] = 0;
                    continue;
                }
                uint32_t nNeighbors = 0;
                do {
                    uint32_t opp = E2E[edge];
                    if (opp == INVALID) {
                        nNeighbors += 2;
                        break;
                    }
                    edge = dedge_next_3(opp);
                    nNeighbors++;
                } while (edge != stop);
                neighborhoodSize[i+1] = nNeighbors;
            }
            SHOW_PROGRESS_RANGE(range, V2E.size(), "Computing cotangent Laplacian (1/2)");
        }
    );

    neighborhoodSize[0] = 0;
    for (uint32_t i=0; i<neighborhoodSize.size()-1; ++i)
        neighborhoodSize[i+1] += neighborhoodSize[i];

    AdjacencyMatrix adj = new Link*[V2E.size() + 1];
    uint32_t nLinks = neighborhoodSize[neighborhoodSize.size()-1];
    Link *links = new Link[nLinks];
    for (uint32_t i=0; i<neighborhoodSize.size(); ++i)
        adj[i] = links + neighborhoodSize[i];

    tbb::parallel_for(
        tbb::blocked_range<uint32_t>(0u, (uint32_t)V.cols(), GRAIN_SIZE),
        [&](const tbb::blocked_range<uint32_t> &range) {
            for (uint32_t i = range.begin(); i != range.end(); ++i) {
                uint32_t edge = V2E[i], stop = edge;
                if (nonManifold[i] || edge == INVALID)
                    continue;
                Link *ptr = adj[i];

                int it = 0;
                do {
                    uint32_t f = edge / 3, curr_idx = edge % 3,
                             next_idx = (curr_idx + 1) % 3,
                             prev_idx = (curr_idx + 2) % 3;

                    if (it == 0) {
                        Vector3f p  = V.col(F(next_idx, f)),
                                 d0 = V.col(F(prev_idx, f)) - p,
                                 d1 = V.col(F(curr_idx, f)) - p;
                        Float cot_weight = 0.0f,
                              sin_alpha = d0.cross(d1).norm();
                        if (sin_alpha > RCPOVERFLOW)
                            cot_weight = d0.dot(d1) / sin_alpha;

                        uint32_t opp = E2E[dedge_prev_3(edge)];
                        if (opp != INVALID) {
                            uint32_t o_f = opp / 3, o_curr_idx = opp % 3,
                                     o_next_idx = (o_curr_idx + 1) % 3,
                                     o_prev_idx = (o_curr_idx + 2) % 3;
                            p  = V.col(F(o_prev_idx, o_f));
                            d0 = V.col(F(o_curr_idx, o_f)) - p;
                            d1 = V.col(F(o_next_idx, o_f)) - p;
                            sin_alpha = d0.cross(d1).norm();
                            if (sin_alpha > RCPOVERFLOW)
                                cot_weight += d0.dot(d1) / sin_alpha;
                        }

                        *ptr++ = Link(F(prev_idx, f), (float) cot_weight * 0.5f);
                    }
                    uint32_t opp = E2E[edge], next = dedge_next_3(opp);
                    if (opp == INVALID || next != stop) {
                        Vector3f p  = V.col(F(prev_idx, f)),
                                 d0 = V.col(F(curr_idx, f)) - p,
                                 d1 = V.col(F(next_idx, f)) - p;
                        Float cot_weight = 0.0f,
                              sin_alpha = d0.cross(d1).norm();
                        if (sin_alpha > RCPOVERFLOW)
                            cot_weight = d0.dot(d1) / sin_alpha;

                        if (opp != INVALID) {
                            uint32_t o_f = opp / 3, o_curr_idx = opp % 3,
                                     o_next_idx = (o_curr_idx + 1) % 3,
                                     o_prev_idx = (o_curr_idx + 2) % 3;
                            p  = V.col(F(o_prev_idx, o_f));
                            d0 = V.col(F(o_curr_idx, o_f)) - p;
                            d1 = V.col(F(o_next_idx, o_f)) - p;
                            sin_alpha = d0.cross(d1).norm();
                            if (sin_alpha > RCPOVERFLOW)
                                cot_weight += d0.dot(d1) / sin_alpha;
                        }

                        *ptr++ = Link(F(next_idx, f), (float) cot_weight * 0.5f);
                        if (opp == INVALID)
                            break;
                    }
                    edge = next;
                    ++it;
                } while (edge != stop);
            }
            SHOW_PROGRESS_RANGE(range, V.cols(), "Computing cotangent Laplacian (2/2)");
        }
    );
    cout << "done. (took " << timeString(timer.value()) << ")" << endl;
    return adj;
}

