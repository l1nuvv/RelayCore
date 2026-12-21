#include "relaycore/core/log.h"
#include "relaycore/core/paths.h"
#include "relaycore/physics/world_query.h"
#include "relaygame/level_session_builder.h"
#include "relaygame/player_controller.h"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string_view>
#include <utility>
#include <toml++/toml.hpp>

namespace
{
    auto vector(const glm::vec3& value) -> toml::array
    {
        return toml::array{value.x, value.y, value.z};
    }

    auto source_report(const RelayCore::AuthoredSourceLocation& source) -> toml::table
    {
        return toml::table{
            {"file", source.file_path}, {"line", source.line}, {"column", source.column}, {"instance", source.instance_name}
        };
    }

    auto report_default_spawn_overlap(const RelayGame::LevelSession& session, std::string_view spawn_classname)
        -> std::optional<toml::table>
    {
        const auto& level = session.level;
        const auto spawn = std::ranges::find_if(level.entities, [&](const auto& entity) {
            return entity.classname == spawn_classname;
        });
        if (spawn == level.entities.end())
            return std::nullopt;

        namespace physics = RelayCore::physics;
        const RelayGame::GroundedPlayerControllerConfig config{};
        const auto bounds =
            physics::make_player_aabb(session.spawn_position, config.collider_radius, config.collider_height);
        const auto blocker = std::ranges::find_if(session.world_colliders, [&](const auto& collider) {
            return (collider.object.kind == physics::WorldObjectKind::Solid
                    || collider.object.kind == physics::WorldObjectKind::PropCollider)
                   && physics::overlaps(bounds, collider.bounds, config.collision_epsilon);
        });
        if (blocker == session.world_colliders.end())
            return std::nullopt;

        const auto& object = blocker->object;
        const bool solid = object.kind == physics::WorldObjectKind::Solid;
        toml::table blocker_report{
            {"kind", solid ? "solid" : "prop_collider"},
            {"index", static_cast<std::int64_t>(object.index)},
            {"bounds", toml::table{{"mins", vector(blocker->bounds.mins)}, {"maxs", vector(blocker->bounds.maxs)}}}
        };
        if (solid && object.index < level.solid_sources.size())
            blocker_report.insert("source", source_report(level.solid_sources[object.index]));
        if (!solid && object.authored_entity_index >= 0)
        {
            const auto index = static_cast<std::size_t>(object.authored_entity_index);
            blocker_report.insert("entity_index", static_cast<std::int64_t>(index));
            if (index < level.entity_sources.size())
                blocker_report.insert("source", source_report(level.entity_sources[index]));
        }

        const auto spawn_index = static_cast<std::size_t>(spawn - level.entities.begin());
        toml::table output{
            {"valid", false},
            {"error", "The authored player_spawn intersects static collision geometry"},
            {"map", session.level_path.generic_string()},
            {"spawn", vector(session.spawn_position)},
            {"spawn_entity_index", static_cast<std::int64_t>(spawn_index)},
            {"blocker", std::move(blocker_report)}
        };
        if (spawn_index < level.entity_sources.size())
            output.insert("spawn_source", source_report(level.entity_sources[spawn_index]));
        return output;
    }

    auto report_exit_failure(const RelayGame::LevelSession& session, std::size_t index, std::string_view error)
        -> toml::table
    {
        const auto& exit = session.exits[index];
        toml::table context{
            {"map", session.level_path.generic_string()},
            {"destination", exit.destination.generic_string()},
            {"entry", exit.entry}
        };
        // The builder appends exits in the order of the authored level_exit entities.
        for (std::size_t entity = 0, exit_index = 0; entity < session.level.entities.size(); ++entity)
            if (session.level.entities[entity].classname == "level_exit" && exit_index++ == index)
            {
                context.insert("entity_index", static_cast<std::int64_t>(entity));
                if (entity < session.level.entity_sources.size())
                    context.insert("source", source_report(session.level.entity_sources[entity]));
                break;
            }
        return toml::table{{"valid", false}, {"error", error}, {"exit", std::move(context)}};
    }

    auto report(const RelayGame::LevelSession& session) -> toml::table
    {
        toml::table result{
            {"valid", true},
            {"map", session.level_path.generic_string()},
            {"spawn", vector(session.spawn_position)},
            {"counts",
             toml::table{
                 {"solids", static_cast<std::int64_t>(session.level.solids.size())},
                 {"prop_colliders", static_cast<std::int64_t>(session.level.prop_colliders.size())},
                 {"entities", static_cast<std::int64_t>(session.level.entities.size())},
                 {"doors", static_cast<std::int64_t>(session.doors.size())},
                 {"usables", static_cast<std::int64_t>(session.usables.size())},
                 {"triggers", static_cast<std::int64_t>(session.triggers.size())},
                 {"turrets", static_cast<std::int64_t>(session.combat.turrets.size())},
                 {"enemies", static_cast<std::int64_t>(session.enemies.size())},
                 {"hazards", static_cast<std::int64_t>(session.combat.hazards.size())},
                 {"mission_steps", static_cast<std::int64_t>(session.mission_definition.steps.size())}
             }}
        };
        if (!session.level.solids.empty())
        {
            auto mins = session.level.solids.front().mins;
            auto maxs = session.level.solids.front().maxs;
            for (const auto& solid : session.level.solids)
            {
                mins = glm::min(mins, solid.mins);
                maxs = glm::max(maxs, solid.maxs);
            }
            result.insert("bounds", toml::table{{"mins", vector(mins)}, {"maxs", vector(maxs)}});
        }
        toml::array entities;
        for (std::size_t i = 0; i < session.level.entities.size(); ++i)
        {
            const auto& entity = session.level.entities[i];
            toml::table properties;
            for (const auto& [key, value] : entity.properties)
                properties.insert(key, value);
            toml::table item{
                {"index", static_cast<std::int64_t>(i)},
                {"classname", entity.classname},
                {"origin", vector(entity.origin)},
                {"properties", std::move(properties)}
            };
            if (i < session.level.entity_sources.size())
                item.insert("source", source_report(session.level.entity_sources[i]));
            entities.push_back(std::move(item));
        }
        result.insert("entities", std::move(entities));
        toml::array bindings;
        for (const auto& binding : session.runtime_registry.bindings())
            bindings.push_back(toml::table{
                {"source", binding.source_handle},
                {"target", binding.target},
                {"resolved_count", binding.resolved_target_count},
                {"resolved_targets", binding.resolved_targets_summary},
                {"file", binding.source_file_path},
                {"line", binding.source_line}
            });
        result.insert("bindings", std::move(bindings));
        toml::array steps;
        for (const auto& step : session.mission_definition.steps)
            steps.push_back(toml::table{{"title", step.title}, {"detail", step.detail}, {"target", step.target}});
        result.insert("mission", std::move(steps));
        toml::array warnings;
        for (const auto& warning : session.authoring_warnings)
            warnings.push_back(toml::table{
                {"message", warning.message},
                {"file", warning.primary_file_path},
                {"line", warning.primary_line},
                {"object", warning.primary_label},
                {"other_file", warning.secondary_file_path},
                {"other_line", warning.secondary_line}
            });
        result.insert("warnings", std::move(warnings));
        return result;
    }
} // namespace

int main(int argc, char** argv)
{
    if (argc != 2 && (argc != 4 || std::string_view{argv[2]} != "--entry"))
    {
        std::cerr << "Usage: relaycore_level_check MAP.toml [--entry NAME]\n";
        return 2;
    }
    int exit_code = 0;
    toml::table output;
    try
    {
        RelayCore::log::init(
            {.enable_console_sink = true,
             .enable_timestamped_log = false,
             .enable_latest_log = false,
             .level = spdlog::level::off}
        );
        const RelayCore::core::GameplayConfig config{};
        const RelayGame::LevelSessionBuilder builder{config};
        const auto path = std::filesystem::absolute(argv[1]).lexically_normal();
        const auto session = argc == 4 ? builder.build_at_entry(path, argv[3]) : builder.build(path);
        if (argc == 2)
        {
            if (auto spawn_error = report_default_spawn_overlap(session, config.spawn_classname))
            {
                output = std::move(*spawn_error);
                exit_code = 1;
            }
        }
        for (std::size_t index = 0; exit_code == 0 && index < session.exits.size(); ++index)
        {
            const auto& exit = session.exits[index];
            try
            {
                (void) builder.build_at_entry(exit.destination, exit.entry);
            } catch (const std::exception& error)
            {
                output = report_exit_failure(session, index, error.what());
                exit_code = 1;
                break;
            }
        }
        if (exit_code == 0)
            output = report(session);
    } catch (const std::exception& error)
    {
        output = toml::table{{"valid", false}, {"error", error.what()}};
        exit_code = 1;
    }
    RelayCore::log::shutdown();
    std::cout << toml::json_formatter{output} << '\n';
    return exit_code;
}
