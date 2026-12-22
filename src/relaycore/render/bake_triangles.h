#pragma once

#include "relaycore/render/irradiance_probes.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <limits>
#include <numeric>

#if defined(_M_X64) || defined(__SSE2__)
#    include <immintrin.h>
#endif

namespace RelayCore::render::detail
{
    inline auto intersect(glm::vec3 origin, glm::vec3 direction, const IrradianceTriangle& t) -> float
    {
        const auto e1 = t.b - t.a, e2 = t.c - t.a;
        const auto p = glm::cross(direction, e2);
        const float determinant = glm::dot(e1, p);
        if (std::abs(determinant) < 1.e-8F)
            return std::numeric_limits<float>::infinity();
        const auto delta = origin - t.a, q = glm::cross(delta, e1);
        const float u = glm::dot(delta, p) / determinant, v = glm::dot(direction, q) / determinant;
        const float distance = glm::dot(e2, q) / determinant;
        return u < 0 || v < 0 || u + v > 1 || distance <= .001F ? std::numeric_limits<float>::infinity() : distance;
    }

    enum class ProbeBake {
        reflection,
        irradiance
    };

    // Preserve each baker's hit and tie rules independently of the shared BVH.
    template<ProbeBake bake>
    class BakeTriangles {
        static constexpr std::size_t leaf_size = 8;
        struct Node {
            glm::vec3 mins{}, maxs{};
            std::size_t begin = 0, end = 0, left = 0, right = 0;
        };
        const std::vector<IrradianceTriangle>& triangles_;
        std::vector<std::size_t> indices_;
        std::vector<Node> nodes_;
        auto build(std::size_t begin, std::size_t end) -> std::size_t
        {
            const auto index = nodes_.size();
            Node node{
                glm::vec3{std::numeric_limits<float>::max()},
                glm::vec3{std::numeric_limits<float>::lowest()},
                begin,
                end
            };
            for (auto i = begin; i < end; ++i)
            {
                const auto& t = triangles_[indices_[i]];
                node.mins = glm::min(node.mins, glm::min(t.a, glm::min(t.b, t.c)));
                node.maxs = glm::max(node.maxs, glm::max(t.a, glm::max(t.b, t.c)));
            }
            if constexpr (bake == ProbeBake::irradiance)
            {
                // Keep grazing hits and equal-distance candidates despite slab rounding.
                const auto padding = 16.F * std::numeric_limits<float>::epsilon()
                                     * glm::max(glm::vec3{1}, glm::max(glm::abs(node.mins), glm::abs(node.maxs)));
                node.mins -= padding;
                node.maxs += padding;
            }
            nodes_.push_back(node);
            if (end - begin > leaf_size)
            {
                const auto extent = node.maxs - node.mins;
                const int axis = extent.x > extent.y ? (extent.x > extent.z ? 0 : 2) : (extent.y > extent.z ? 1 : 2);
                const auto middle = begin + (end - begin) / 2;
                std::nth_element(
                    indices_.begin() + begin,
                    indices_.begin() + middle,
                    indices_.begin() + end,
                    [&](auto a, auto b) {
                        const auto& x = triangles_[a];
                        const auto& y = triangles_[b];
                        return x.a[axis] + x.b[axis] + x.c[axis] < y.a[axis] + y.b[axis] + y.c[axis];
                    }
                );
                nodes_[index].left = build(begin, middle);
                nodes_[index].right = build(middle, end);
            }
            return index;
        }
        void hit_leaf(
            const Node& node,
            glm::vec3 origin,
            glm::vec3 direction,
            float& distance,
            const IrradianceTriangle*& triangle
        ) const
        {
            for (auto i = node.begin; i < node.end; ++i)
            {
                const auto& t = triangles_[indices_[i]];
                const auto candidate = intersect(origin, direction, t);
                // Reflection historically resolves ties in traversal order.
                if (candidate < distance
                    || (bake == ProbeBake::irradiance && candidate == distance && triangle && &t < triangle))
                {
                    distance = candidate;
                    triangle = &t;
                }
            }
        }
        void
        hit(std::size_t index,
            glm::vec3 origin,
            glm::vec3 direction,
            float& distance,
            const IrradianceTriangle*& triangle) const
        {
            const auto& node = nodes_[index];
            float near = 0, far = distance;
            for (int axis = 0; axis < 3; ++axis)
            {
                if (bake == ProbeBake::irradiance ? direction[axis] == 0 : std::abs(direction[axis]) < 1.e-8F)
                {
                    if (origin[axis] < node.mins[axis] || origin[axis] > node.maxs[axis])
                        return;
                } else
                {
                    const float a = (node.mins[axis] - origin[axis]) / direction[axis];
                    const float b = (node.maxs[axis] - origin[axis]) / direction[axis];
                    near = std::max(near, std::min(a, b));
                    far = std::min(far, std::max(a, b));
                    if (near > far)
                        return;
                }
            }
            if (node.left)
            {
                hit(node.left, origin, direction, distance, triangle);
                hit(node.right, origin, direction, distance, triangle);
            } else
                hit_leaf(node, origin, direction, distance, triangle);
        }

#if defined(_M_X64) || defined(__SSE2__)
        // Each SIMD lane is one triangle. Keep the scalar cross/dot operation order;
        // the cached product contains the exact result, not an approximate lighting solution.
        struct FourVec {
            __m128 x, y, z;
        };
        struct FourTriangles {
            FourVec a, e1, e2;
        };
        std::vector<FourTriangles> leaf_triangles_;

        void pack_leaves()
        {
            std::size_t batch_count = 0;
            for (const auto& node : nodes_)
                if (!node.left)
                    batch_count += (node.end - node.begin + 3) / 4;
            leaf_triangles_.reserve(batch_count);
            for (auto& node : nodes_)
            {
                if (node.left)
                    continue;
                // An interior node has two children. In a leaf the unused right slot
                // records its first batch, while begin/end retain the authored index lookup.
                node.right = leaf_triangles_.size();
                for (auto first = node.begin; first < node.end; first += 4)
                {
                    const auto gather = [&](auto member, int axis) {
                        // Repeat the final triangle for padding; only real lanes are considered below.
                        const auto get = [&](std::size_t k) {
                            return (triangles_[indices_[std::min(first + k, node.end - 1)]].*member)[axis];
                        };
                        return _mm_setr_ps(get(0), get(1), get(2), get(3));
                    };
                    const auto vertex = [&](auto member) {
                        return FourVec{gather(member, 0), gather(member, 1), gather(member, 2)};
                    };
                    const auto a = vertex(&IrradianceTriangle::a), b = vertex(&IrradianceTriangle::b),
                               c = vertex(&IrradianceTriangle::c);
                    leaf_triangles_.push_back({a, difference(b, a), difference(c, a)});
                }
            }
        }
        static auto difference(FourVec a, FourVec b) -> FourVec
        {
            return {_mm_sub_ps(a.x, b.x), _mm_sub_ps(a.y, b.y), _mm_sub_ps(a.z, b.z)};
        }
        static auto cross(FourVec a, FourVec b) -> FourVec
        {
            return {
                _mm_sub_ps(_mm_mul_ps(a.y, b.z), _mm_mul_ps(a.z, b.y)),
                _mm_sub_ps(_mm_mul_ps(a.z, b.x), _mm_mul_ps(a.x, b.z)),
                _mm_sub_ps(_mm_mul_ps(a.x, b.y), _mm_mul_ps(a.y, b.x))
            };
        }
        static auto dot(FourVec a, FourVec b) -> __m128
        {
            return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a.x, b.x), _mm_mul_ps(a.y, b.y)), _mm_mul_ps(a.z, b.z));
        }
        static auto broadcast(glm::vec3 a) -> FourVec
        {
            return {_mm_set1_ps(a.x), _mm_set1_ps(a.y), _mm_set1_ps(a.z)};
        }
        static auto candidates(FourVec o, FourVec d, const FourTriangles& t) -> __m128
        {
            const auto p = cross(d, t.e2), delta = difference(o, t.a), q = cross(delta, t.e1);
            const auto det = dot(t.e1, p);
            const auto bad_det = _mm_cmplt_ps(_mm_andnot_ps(_mm_set1_ps(-0.F), det), _mm_set1_ps(1.e-8F));
            // The scalar path returns before dividing on parallel or degenerate triangles.
            const auto divisor = _mm_or_ps(_mm_and_ps(bad_det, _mm_set1_ps(1.F)), _mm_andnot_ps(bad_det, det));
            const auto u = _mm_div_ps(dot(delta, p), divisor), v = _mm_div_ps(dot(d, q), divisor);
            const auto dist = _mm_div_ps(dot(t.e2, q), divisor);
            const auto outside = _mm_or_ps(
                _mm_or_ps(_mm_cmplt_ps(u, _mm_setzero_ps()), _mm_cmplt_ps(v, _mm_setzero_ps())),
                _mm_cmpgt_ps(_mm_add_ps(u, v), _mm_set1_ps(1.F))
            );
            const auto invalid = _mm_or_ps(_mm_or_ps(bad_det, outside), _mm_cmple_ps(dist, _mm_set1_ps(.001F)));
            return _mm_or_ps(
                _mm_and_ps(invalid, _mm_set1_ps(std::numeric_limits<float>::infinity())),
                _mm_andnot_ps(invalid, dist)
            );
        }

        struct PackedSlabRay {
            __m128 origin, direction;

            auto operator()(const Node& node, float distance) const -> bool
            {
                const auto mins = _mm_set_ps(0, node.mins.z, node.mins.y, node.mins.x);
                const auto maxs = _mm_set_ps(0, node.maxs.z, node.maxs.y, node.maxs.x);
                const auto a = _mm_div_ps(_mm_sub_ps(mins, origin), direction);
                const auto b = _mm_div_ps(_mm_sub_ps(maxs, origin), direction);
                const auto lower = _mm_min_ps(a, b), upper = _mm_max_ps(a, b);
                const auto lower_y = _mm_shuffle_ps(lower, lower, _MM_SHUFFLE(0, 0, 0, 1));
                const auto upper_y = _mm_shuffle_ps(upper, upper, _MM_SHUFFLE(0, 0, 0, 1));
                const auto near = _mm_max_ss(_mm_max_ss(lower, lower_y), _mm_movehl_ps(lower, lower));
                const auto far = _mm_min_ss(_mm_min_ss(upper, upper_y), _mm_movehl_ps(upper, upper));
                // With no unordered quotients, near can only rise and far can only fall.
                // Test the same closed interval after reducing all three axes.
                return _mm_comile_ss(_mm_max_ss(near, _mm_setzero_ps()), _mm_min_ss(far, _mm_set_ss(distance))) != 0;
            }
        };
        template<bool batched>
        void hit_packed(
            std::size_t index,
            glm::vec3 origin,
            glm::vec3 direction,
            const PackedSlabRay& bounds_hit,
            float& distance,
            const IrradianceTriangle*& triangle
        ) const
        {
            const auto& node = nodes_[index];
            if (!bounds_hit(node, distance))
                return;
            if (node.left)
            {
                hit_packed<batched>(node.left, origin, direction, bounds_hit, distance, triangle);
                hit_packed<batched>(node.right, origin, direction, bounds_hit, distance, triangle);
            } else if constexpr (!batched)
                hit_leaf(node, origin, direction, distance, triangle);
            else
                for (auto i = node.begin; i < node.end; i += 4)
                {
                    const auto hits = candidates(
                        broadcast(origin),
                        broadcast(direction),
                        leaf_triangles_[node.right + (i - node.begin) / 4]
                    );
                    const auto limit = _mm_set1_ps(distance);
                    const int mask = _mm_movemask_ps(triangle ? _mm_cmple_ps(hits, limit) : _mm_cmplt_ps(hits, limit));
                    if (!mask)
                        continue;
                    alignas(16) float ds[4];
                    _mm_store_ps(ds, hits);
                    for (auto j = i; j < std::min(i + 4, node.end); ++j)
                    {
                        if (!(mask & (1 << (j - i))))
                            continue;
                        const auto& t = triangles_[indices_[j]];
                        const auto candidate = ds[j - i];
                        if (candidate < distance || (candidate == distance && triangle && &t < triangle))
                        {
                            distance = candidate;
                            triangle = &t;
                        }
                    }
                }
        }
#endif

    public:
        explicit BakeTriangles(
            const std::vector<IrradianceTriangle>& triangles,
            [[maybe_unused]] std::size_t primary_rays = std::numeric_limits<std::size_t>::max()
        ) : triangles_(triangles), indices_(triangles.size())
        {
            std::iota(indices_.begin(), indices_.end(), 0);
            if (!indices_.empty())
                build(0, indices_.size());
#if defined(_M_X64) || defined(__SSE2__)
            if constexpr (bake == ProbeBake::irradiance)
                // Bound transient storage by useful work: do not prepare more than one
                // leaf of geometry per primary ray for sparse grids over dense models.
                if (triangles.size() / leaf_size + (triangles.size() % leaf_size != 0) <= primary_rays)
                    pack_leaves();
#endif
        }
        auto hit(glm::vec3 origin, glm::vec3 direction, float& distance) const -> const IrradianceTriangle*
        {
            const IrradianceTriangle* triangle = nullptr;
#if defined(_M_X64) || defined(__SSE2__)
            if constexpr (bake == ProbeBake::irradiance)
            {
                // Triangle vertices are validated finite before build; padding can only widen a slab.
                // Keep scalar zero-axis and unordered behavior, including subnormal directions on FTZ hosts.
                if (!nodes_.empty() && std::isfinite(origin.x) && std::isfinite(origin.y) && std::isfinite(origin.z)
                    && std::isnormal(direction.x) && std::isnormal(direction.y) && std::isnormal(direction.z)
                    && !std::isnan(distance))
                {
                    const PackedSlabRay bounds_hit{
                        _mm_set_ps(0, origin.z, origin.y, origin.x),
                        _mm_set_ps(1, direction.z, direction.y, direction.x)
                    };
                    if (leaf_triangles_.empty())
                        hit_packed<false>(0, origin, direction, bounds_hit, distance, triangle);
                    else
                        hit_packed<true>(0, origin, direction, bounds_hit, distance, triangle);
                    return triangle;
                }
            }
#endif
            if (!nodes_.empty())
                hit(0, origin, direction, distance, triangle);
            return triangle;
        }
    };
} // namespace RelayCore::render::detail
