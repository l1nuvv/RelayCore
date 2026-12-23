#include "relaygame/relay_exchange_visual.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

using RelayGame::RelayExchangeFeedback;

TEST_CASE("relay presentation has exactly one sound event and expires independently")
{
    RelayExchangeFeedback event;
    CHECK_FALSE(event.active());
    CHECK_FALSE(event.consume_sound());
    event.begin({1, 0, 2}, {8, 3, 9});
    CHECK(event.active());
    CHECK(event.consume_sound());
    CHECK_FALSE(event.consume_sound());
    event.advance(-.1F);
    CHECK(event.age == 0);
    for (int tick = 0; tick < 25; ++tick)
        event.advance(1.F / 120);
    CHECK(event.active());
    event.advance(1.F);
    CHECK_FALSE(event.active());
    CHECK_FALSE(event.consume_sound());
    event.begin({8, 3, 9}, {1, 0, 2});
    CHECK(event.departure == glm::vec3{8, 3, 9});
    CHECK(event.arrival == glm::vec3{1, 0, 2});
    CHECK(event.age == 0);
    CHECK(event.consume_sound());
    event = {};
    CHECK_FALSE(event.active());
    CHECK_FALSE(event.consume_sound());
}

TEST_CASE("relay contact mesh and animation stay on the two accepted world endpoints")
{
    const auto mesh = RelayGame::make_relay_exchange_mesh();
    CHECK(mesh.vertices.size() == 66);
    CHECK(mesh.indices.size() == 240);
    for (const auto index : mesh.indices)
        REQUIRE(index < mesh.vertices.size());
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3)
    {
        const auto a = mesh.vertices[mesh.indices[i]].position;
        const auto b = mesh.vertices[mesh.indices[i + 1]].position;
        const auto c = mesh.vertices[mesh.indices[i + 2]].position;
        CHECK(glm::length(glm::cross(b - a, c - a)) > .00001F);
    }

    RelayExchangeFeedback event;
    for (float floor_delta : {0.F, 3.F, -3.F})
    {
        event.begin({1, 4, 2}, {8, 4 + floor_delta, 9});
        float previous_departure = 0, previous_arrival = 2, previous_band = 2;
        while (event.active())
        {
            const auto models = RelayGame::relay_exchange_models(event);
            const auto departure = glm::vec3(models[0][3]) - event.departure;
            const auto arrival = glm::vec3(models[1][3]) - event.arrival;
            CHECK(departure.x == 0);
            CHECK(departure.z == 0);
            CHECK(arrival.x == 0);
            CHECK(arrival.z == 0);
            CHECK(departure.y >= previous_departure);
            CHECK(arrival.y <= previous_arrival);
            const float band = glm::length(glm::vec3(models[0][1]));
            CHECK(band <= previous_band);
            CHECK(band > 0);
            CHECK(glm::length(glm::vec3(models[0][0])) < 1.F);
            CHECK(glm::length(glm::vec3(models[1][0])) < 1.F);
            previous_departure = departure.y;
            previous_arrival = arrival.y;
            previous_band = band;
            event.advance(1.F / 120);
        }
    }
}
