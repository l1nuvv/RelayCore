#include "relaycore/core/spatial_index_2d.h"

#include <cmath>
#include <cstdint>
#include <doctest/doctest.h>
#include <limits>
#include <vector>

TEST_CASE("spatial index rejects unrepresentable and unbounded cell ranges")
{
    RelayCore::core::SpatialIndex2D<std::uint32_t> index;
    index.reset(1);
    std::vector<std::uint32_t> results;

    const RelayCore::physics::Aabb unrepresentable{{1.0e20F, 0.0F, 0.0F}, {1.0e20F, 0.0F, 0.0F}};
    CHECK_THROWS_WITH(index.insert(unrepresentable, 0), doctest::Contains("signed cell range"));
    CHECK_THROWS_WITH(index.query(unrepresentable, results), doctest::Contains("signed cell range"));

    const RelayCore::physics::Aabb oversized{{-1000.0F, 0.0F, -1000.0F}, {1000.0F, 0.0F, 1000.0F}};
    CHECK_THROWS_WITH(index.insert(oversized, 0), doctest::Contains("too many cells"));
    CHECK_THROWS_WITH(index.query(oversized, results), doctest::Contains("too many cells"));

    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS_AS(index.insert({{nan, 0.0F, 0.0F}, {1.0F, 0.0F, 1.0F}}, 0), std::out_of_range);
    CHECK_THROWS_AS(index.set_cell_size(nan), std::invalid_argument);
}

TEST_CASE("spatial index keeps signed cell boundaries and ordered unique candidates")
{
    const auto at = [](float x) {
        return RelayCore::physics::Aabb{{x, 0.0F, 0.0F}, {x, 0.0F, 0.0F}};
    };
    for (const float cell_size : {4.0F, 3.0F})
    {
        RelayCore::core::SpatialIndex2D<std::uint32_t> index{cell_size};
        index.reset(3);
        index.insert(at(0.0F), 0);
        index.insert({{-cell_size, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}}, 1);
        index.insert(at(-2.0F * cell_size), 2);

        std::vector<std::uint32_t> results;
        index.query(at(-cell_size), results);
        CHECK((results == std::vector<std::uint32_t>{1}));
        index.query(at(std::nextafter(-cell_size, -2.0F * cell_size)), results);
        CHECK((results == std::vector<std::uint32_t>{2}));
        index.query(at(std::nextafter(0.0F, -1.0F)), results);
        CHECK((results == std::vector<std::uint32_t>{1}));
        index.query({{-cell_size, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}}, results);
        CHECK((results == std::vector<std::uint32_t>{1, 0}));
    }

    RelayCore::core::SpatialIndex2D<std::uint32_t> index{1.0F};
    index.reset(2);
    const auto limit = static_cast<float>(static_cast<double>(std::numeric_limits<int>::max()) + 1.0);
    CHECK_NOTHROW(index.insert(at(-limit), 0));
    CHECK_NOTHROW(index.insert(at(std::nextafter(limit, 0.0F)), 1));
    CHECK_THROWS_AS(index.validate_bounds(at(limit)), std::out_of_range);
    CHECK_THROWS_AS(
        index.validate_bounds(at(std::nextafter(-limit, -std::numeric_limits<float>::infinity()))), std::out_of_range
    );
}
