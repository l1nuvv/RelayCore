#include "relaycore/core/paths.h"
#include "relaycore/world/blockout_loader.h"
#include "relaygame/save_game.h"
#include "relaygame/world_environment.h"
#include "relaygame/glass_crack_geometry.h"

#include <algorithm>
#include <doctest/doctest.h>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

TEST_CASE("environment reacts to power and cooling with delayed lamps and a coasting fan")
{
    RelayCore::BlockoutLevel level;
    RelayCore::EntitySpawnData fan;
    fan.classname = "world_effect";
    fan.properties = {{"kind", "fan"}, {"required_target", "cooling"}};
    auto steam = fan;
    steam.properties = {{"kind", "steam"}, {"stop_target", "cooling"}};
    auto lamp = fan;
    lamp.classname = "render_light";
    lamp.properties = {{"required_target", "power"}, {"start_delay", "0.5"}};
    level.entities = {fan, steam, lamp};
    auto effects = RelayGame::build_world_environment(level);
    RelayGame::update_world_environment(effects, {}, 2);
    CHECK(effects[0].strength == 0);
    const float stopped_pitch = RelayGame::fan_motor_pitch(effects[0]);
    CHECK(effects[1].strength > 0.95F);
    CHECK(effects[2].strength == 0);
    const std::vector<std::string> targets{"power", "cooling"};
    RelayGame::update_world_environment(effects, targets, 0.1F);
    CHECK(effects[0].strength > 0);
    CHECK(effects[0].strength < 0.1F);
    const float starting_pitch = RelayGame::fan_motor_pitch(effects[0]);
    CHECK(starting_pitch > stopped_pitch);
    CHECK(starting_pitch < 1.0F);
    CHECK(effects[2].strength == 0);
    for (int i = 0; i < 120; ++i)
        RelayGame::update_world_environment(effects, targets, 0.05F);
    CHECK(effects[0].strength > 0.98F);
    const float running_pitch = RelayGame::fan_motor_pitch(effects[0]);
    CHECK(running_pitch == doctest::Approx(1.0F).epsilon(.01F));
    CHECK(effects[1].strength < 0.001F);
    CHECK(effects[2].strength == 1);
    const auto phase = effects[0].phase;
    RelayGame::update_world_environment(effects, targets, 0);
    CHECK(effects[0].phase == phase);
    RelayGame::update_world_environment(effects, {}, 0.1F);
    CHECK(effects[0].strength > 0.8F);
    CHECK(RelayGame::fan_motor_pitch(effects[0]) < running_pitch);
    CHECK(effects[2].strength == 0);
}

TEST_CASE("Continue settles Power Restoration machinery but restarts sparks with their audio")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto level = RelayCore::load_blockout_level(RelayCore::core::asset_path("levels/power_restoration.toml"));
    auto effects = RelayGame::build_world_environment(level);
    const std::vector<std::string> saved_targets{"facility_power", "cooling_running"};
    RelayGame::settle_restored_world_environment(effects, saved_targets);

    const auto live = std::ranges::find(effects, "bus_reconnected", &RelayGame::EnvironmentEffect::stop_target);
    const auto repaired = std::ranges::find_if(effects, [](const auto& effect) {
        return effect.kind == RelayGame::EnvironmentKind::Sparks && effect.stop_target == "facility_power";
    });
    const auto fan = std::ranges::find_if(effects, [](const auto& effect) {
        return effect.kind == RelayGame::EnvironmentKind::Fan && effect.delay > 0;
    });
    REQUIRE(live != effects.end());
    REQUIRE(live->kind == RelayGame::EnvironmentKind::Sparks);
    REQUIRE(repaired != effects.end());
    REQUIRE(fan != effects.end());
    CHECK(live->strength == 1);
    CHECK(live->age == 0);
    CHECK(repaired->strength == 0);
    CHECK(fan->strength > .99F);
    RelayGame::update_world_environment(effects, saved_targets, .05F);
    CHECK(live->age == doctest::Approx(.05F));
}

TEST_CASE("environment rejects invalid authored effects")
{
    RelayCore::BlockoutLevel level;
    RelayCore::EntitySpawnData effect;
    effect.classname = "world_effect";
    effect.properties = {{"kind", "steam"}, {"scale", "nan"}};
    level.entities.push_back(effect);
    CHECK_THROWS_WITH(
        (void) RelayGame::build_world_environment(level),
        "world_effect.scale must be finite numeric data"
    );
    level.entities[0].properties = {{"kind", "decal"}, {"mark", "unknown"}};
    CHECK_THROWS((void) RelayGame::build_world_environment(level));
    level.entities[0].properties = {{"kind", "fan"}, {"scale", ""}};
    CHECK_THROWS((void) RelayGame::build_world_environment(level));
}

TEST_CASE("lamp fixtures reject invalid dimensions and follow stop and damaged states")
{
    RelayCore::BlockoutLevel level;
    RelayCore::EntitySpawnData lamp;
    lamp.classname = "render_light";
    lamp.properties =
        {{"stop_target", "running"}, {"state", "damaged"}, {"fixture_width", "1.2"}, {"fixture_depth", "0.28"}};
    level.entities = {lamp};
    auto effects = RelayGame::build_world_environment(level);
    CHECK(effects[0].strength == doctest::Approx(.08F));
    RelayGame::update_world_environment(effects, {}, .3F);
    CHECK(effects[0].strength == 1);
    const std::vector<std::string> running{"running"};
    RelayGame::update_world_environment(effects, running, 0);
    CHECK(effects[0].strength == 0);
    RelayGame::update_world_environment(effects, {}, 0);
    CHECK(effects[0].strength == 1);
    for (const auto* key : {"fixture_width", "fixture_depth"})
    {
        level.entities[0].properties[key] = "-1";
        CHECK_THROWS_WITH(
            (void) RelayGame::build_world_environment(level),
            "render_light: fixture_width must be >= 0 and fixture_depth > 0"
        );
        level.entities[0].properties[key] = "nan";
        CHECK_THROWS((void) RelayGame::build_world_environment(level));
        level.entities[0].properties[key] = "1";
    }
    level.entities[0].properties["fixture_width"] = "0";
    CHECK_NOTHROW((void) RelayGame::build_world_environment(level));
    level.entities[0].properties["fixture_depth"] = "0";
    CHECK_THROWS((void) RelayGame::build_world_environment(level));
}

TEST_CASE("World effect audio offset leaves its visual origin and saved revision unchanged")
{
    RelayCore::BlockoutLevel level;
    RelayCore::EntitySpawnData steam;
    steam.classname = "world_effect";
    steam.origin = {39.30F, 1.68F, 34.6F};
    steam.angles = {270, 0, 0};
    steam.properties = {{"kind", "steam"}, {"stop_target", "transfer_running"}, {"scale", "0.45"}};
    level.entities.push_back(steam);

    const auto original = RelayGame::fingerprint_level(level);
    const auto unshifted = RelayGame::build_world_environment(level).front();
    CHECK(RelayGame::environment_sound_origin(unshifted) == steam.origin);

    auto& properties = level.entities.front().properties;
    properties["audio_forward_offset"] = "0.27";
    const auto shifted = RelayGame::build_world_environment(level).front();
    const auto audio = RelayGame::environment_sound_origin(shifted);
    CHECK(audio.x == doctest::Approx(39.03F));
    CHECK(audio.y == steam.origin.y);
    CHECK(audio.z == doctest::Approx(steam.origin.z));
    CHECK(shifted.origin == steam.origin);
    CHECK(RelayGame::fingerprint_level(level) == original);

    properties["stop_target"] = "different_gameplay_target";
    CHECK(RelayGame::fingerprint_level(level) != original);
    properties["audio_forward_offset"] = "-0.01";
    CHECK_THROWS((void) RelayGame::build_world_environment(level));
    properties["audio_forward_offset"] = "nan";
    CHECK_THROWS((void) RelayGame::build_world_environment(level));
    properties["audio_forward_offset"] = "0.27";
    properties["kind"] = "decal";
    CHECK_THROWS((void) RelayGame::build_world_environment(level));
}

TEST_CASE("Foundation Pump ceiling strip breathes in standby and fills when the pump starts")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    auto level = RelayCore::load_blockout_level(RelayCore::core::asset_path("levels/foundation_pump.toml"));
    auto effects = RelayGame::build_world_environment(level);
    using Kind = RelayGame::EnvironmentKind;
    const auto strip = std::ranges::find(effects, Kind::StatusStrip, &RelayGame::EnvironmentEffect::kind);
    REQUIRE(strip != effects.end());
    CHECK(strip->required_target == "pump_running");
    CHECK(strip->origin == glm::vec3{-1.4F, 4.6F, 1});
    CHECK(strip->light_index == -1);
    CHECK(strip->strength == 0);
    CHECK(strip->phase == doctest::Approx(.25F));
    const std::vector<std::string> unrelated{"pump_button"}, running{"pump_running"};
    RelayGame::update_world_environment(effects, unrelated, 1.5F);
    CHECK(strip->phase == doctest::Approx(.75F));
    CHECK(strip->strength == 0);
    RelayGame::update_world_environment(effects, running, .5F);
    CHECK(strip->strength == doctest::Approx(.5F));
    RelayGame::update_world_environment(effects, running, .5F);
    CHECK(strip->strength == 1);
    RelayGame::settle_restored_world_environment(effects, {});
    CHECK(strip->strength == 0);
    RelayGame::settle_restored_world_environment(effects, running);
    CHECK(strip->strength == 1);

    const auto previous = RelayGame::fingerprint_level(level);
    const auto fixture = std::ranges::find_if(level.entities, [](const auto& e) {
        return e.classname == "render_light" && e.properties.contains("status_target");
    });
    REQUIRE(fixture != level.entities.end());
    fixture->properties["fixture_width"] = "0";
    CHECK_THROWS((void) RelayGame::build_world_environment(level));
    fixture->properties["fixture_width"] = "1.09";
    fixture->properties.erase("status_target");
    CHECK(RelayGame::matches_level_fingerprint(level, previous));
    CHECK(std::ranges::none_of(RelayGame::build_world_environment(level),
                               [](const auto& e) { return e.kind == Kind::StatusStrip; }));
}

TEST_CASE("pump service gauges track each real drive and relief of the discharge lock")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto level = RelayCore::load_blockout_level(RelayCore::core::asset_path("levels/foundation_pump.toml"));
    auto effects = RelayGame::build_world_environment(level);
    using Kind = RelayGame::EnvironmentKind;
    const auto gauge = [&](std::string_view required, std::string_view stop) -> const RelayGame::EnvironmentEffect& {
        const auto it = std::ranges::find_if(effects, [&](const auto& effect) {
            return effect.kind == Kind::Dial && effect.required_target == required && effect.stop_target == stop;
        });
        REQUIRE(it != effects.end());
        return *it;
    };
    const auto& i = gauge("pump_i_started", "");
    const auto& ii = gauge("pump_ii_started", "");
    const auto& lock = gauge("", "pump_running");
    const auto& outlet = gauge("pump_running", "");
    const auto indicator = [&](std::string_view required, std::string_view stop)
        -> const RelayGame::EnvironmentEffect& {
        const auto it = std::ranges::find_if(effects, [&](const auto& effect) {
            return effect.kind == Kind::FloatIndicator && effect.required_target == required && effect.stop_target == stop;
        });
        REQUIRE(it != effects.end());
        return *it;
    };
    const auto& inlet_i = indicator("pump_i_inlet", "");
    const auto& inlet_ii = indicator("", "pump_ii_inlet_closed");
    RelayGame::settle_restored_world_environment(effects, {});
    CHECK(i.strength == 0);
    CHECK(ii.strength == 0);
    CHECK(lock.strength == 1);
    CHECK(outlet.strength == 0);
    CHECK(inlet_i.strength == 0);
    CHECK(inlet_ii.strength == 1); // The reserve is normally OPEN.
    const std::vector<std::string> closed_reserve{"pump_i_inlet", "pump_ii_inlet_closed"};
    RelayGame::settle_restored_world_environment(effects, closed_reserve);
    CHECK(inlet_i.strength == 1);
    CHECK(inlet_ii.strength == 0);
    RelayGame::settle_restored_world_environment(effects, {});
    CHECK(inlet_ii.strength == 1); // reopening is visible and reversible
    const std::vector<std::string> first{"pump_i_started"};
    RelayGame::update_world_environment(effects, first, 1.F);
    CHECK(i.strength == 1);
    CHECK(ii.strength == 0);
    CHECK(lock.strength == 1);
    const std::vector<std::string> running{"pump_i_started", "pump_ii_started", "pump_running"};
    RelayGame::settle_restored_world_environment(effects, running);
    CHECK(i.strength == 1);
    CHECK(ii.strength == 1);
    CHECK(lock.strength == 0);
    CHECK(outlet.strength == 1);
}

TEST_CASE("Glass damage is clipped to the pane and only the authored transom breaks")
{
    using namespace RelayCore;
    using namespace RelayCore::physics;
    using namespace RelayGame;
    BlockoutLevel level;
    EntitySpawnData transom;
    transom.classname = "world_effect";
    transom.origin = {2,3,4};
    transom.properties = {{"kind","breakable_glass"},{"glass_id","service_transom"},
                          {"axis","x"},{"width",".88"},{"height",".61"}};
    level.entities = {transom};
    auto effects = build_world_environment(level);
    REQUIRE(effects[0].glass_pane);
    std::vector<WorldCollider> solids{{{{-.02F,0,0},{.02F,2,2}},
        SurfaceMaterial::Glass,{WorldObjectKind::Solid,0}}};
    std::vector<WorldCollider> blockers;
    append_glass_blockers(effects,blockers);
    REQUIRE(blockers.size() == 1);
    std::vector<BulletImpactMark> marks;
    auto strike = [](const WorldCollider& c, glm::vec3 p) {
        return WorldQueryHit{1,1,p,{-1,0,0},SurfaceMaterial::Glass,c.object};
    };
    for (int n=0;n<6;++n)
        apply_glass_impact(effects,solids,strike(solids[0],{-.02F,1,.05F}),marks);
    REQUIRE(marks.size() == 6);
    CHECK(marks[0].hit.position.x == 0.F);
    CHECK(marks[0].radius == doctest::Approx(.145F));
    REQUIRE(marks[0].glass_bounds);
    // Opposite side and near the edge: the impact stays exactly at its own position.
    auto reverse = strike(solids[0],{.02F,1.8F,1.997F});
    reverse.normal={1,0,0};
    const auto near_edge=glass_surface_mark(effects,solids,reverse,.145F);
    REQUIRE(near_edge);
    CHECK(near_edge->hit.position == glm::vec3{0,1.8F,1.997F});
    CHECK(near_edge->hit.normal == glm::vec3{1,0,0});
    RelayCore::render::CpuColorMeshData clipped;
    const auto vertex=[](glm::vec3 p){return RelayCore::render::ColorVertex{p,{1,1,1},{1,0,0},22};};
    GlassCracks::clipped_triangle(clipped,{vertex({0,1.8F,1.997F}),vertex({0,1.7F,2.1F}),
                                         vertex({0,1.9F,1.94F})},*near_edge->glass_bounds,0);
    REQUIRE_FALSE(clipped.vertices.empty());
    for (const auto& v : clipped.vertices)
        CHECK(v.position.z<=2.F);
    const auto hit = strike(blockers[0],{1.9775F,3,4});
    apply_glass_impact(effects,solids,hit,marks);
    apply_glass_impact(effects,solids,strike(blockers[0],{1.9775F,3.13F,4.21F}),marks);
    CHECK_FALSE(effects[0].glass_pane->broken());
    const auto branches=GlassCracks::progressive_branches(marks[6],marks[7]);
    REQUIRE_FALSE(branches.empty());
    CHECK(std::ranges::any_of(branches,[&](const auto& b){return b.start==marks[6].hit.position;}));
    CHECK(std::ranges::any_of(branches,[&](const auto& b){return b.start==marks[7].hit.position;}));
    for (const auto& b : branches)
        for (const auto p : {b.start,b.end})
        {
            CHECK(p.y>=blockers[0].bounds.mins.y);
            CHECK(p.y<=blockers[0].bounds.maxs.y);
            CHECK(p.z>=blockers[0].bounds.mins.z);
            CHECK(p.z<=blockers[0].bounds.maxs.z);
        }
    apply_glass_impact(effects,solids,hit,marks);
    CHECK(effects[0].glass_pane->broken());
    CHECK(marks.size() == 6); // Ordinary panes retain their damage.
    blockers.clear();
    append_glass_blockers(effects,blockers);
    CHECK(blockers.empty());
    const auto& pane = *effects[0].glass_pane;
    CHECK(std::ranges::any_of(pane.shards,[](const auto& shard){return shard.velocity.x > 0;}));
    CHECK(std::ranges::any_of(pane.shards,[](const auto& shard){return shard.velocity.x < 0;}));
}
