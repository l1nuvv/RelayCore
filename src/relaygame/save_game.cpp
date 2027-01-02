#include "relaygame/save_game.h"

#include "relaycore/core/paths.h"
#include "relaycore/world/blockout_level.h"
#include "relaygame/level_session_builder.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <toml++/toml.hpp>
#include <unordered_set>

namespace RelayGame
{
    namespace
    {
        // Names changed in localized dialogue only. Preserve the exact historical
        // map content fingerprints and previously discovered journal entries
        // without relaxing validation of any other authored property.
        constexpr std::string_view old_fuse_note =
            "Предохранитель взят. На листе «Нижние галереи свободны. В. Сомова».";
        constexpr std::string_view fuse_note = "Предохранитель взят. На листе «Нижние галереи свободны. Клэр Морган».";
        constexpr std::string_view old_shift_intro =
            "Вера Сомова, аварийная смена. Верхний шлюз держим вручную. Верни питание насосам.";
        constexpr std::string_view shift_intro =
            "Клэр Морган, аварийная смена. Верхний шлюз держим вручную. Верни питание насосам.";
        constexpr std::string_view old_shift_clue = "Внизу числится ещё один дежурный — Л. Рудин.";
        constexpr std::string_view shift_clue = "Внизу числится ещё один дежурный — Томас Рид.";

        auto fingerprint_identity_text(
            const RelayCore::EntitySpawnData& entity,
            std::string_view key,
            std::string_view value
        ) -> std::string_view
        {
            const auto is = [&](const char* property, std::string_view expected) {
                const auto found = entity.properties.find(property);
                return found != entity.properties.end() && found->second == expected;
            };
            if (entity.classname == "gameplay_entity" && key == "success_message")
            {
                if (is("targetname", "power_fuse") && value == fuse_note)
                    return old_fuse_note;
                if (is("targetname", "intake_key") && value == shift_clue)
                    return old_shift_clue;
            }
            if (entity.classname == "mission_step" && key == "detail" && is("target", "power_fuse")
                && value == shift_intro)
                return old_shift_intro;
            return value;
        }

        auto current_instruction_text(std::string_view id, std::string text) -> std::string
        {
            if (id == "power_restoration/power_fuse/pickup" && text == old_fuse_note)
                return std::string{fuse_note};
            if (id == "foundation_intake/intake_key/pickup" && text == old_shift_clue)
                return std::string{shift_clue};
            return text;
        }

        template<typename T>
        auto required(const toml::table& table, const char* key) -> T
        {
            const auto value = table[key].value<T>();
            if (!value)
                throw std::runtime_error(std::string{"Save: missing or invalid field "} + key);
            return *value;
        }

        auto number(const toml::table& table, const char* key, float low = 0, float high = 1.0e9F) -> float
        {
            const auto value = required<double>(table, key);
            if (!std::isfinite(value) || value < low || value > high)
                throw std::runtime_error(std::string{"Save: out-of-range field "} + key);
            return static_cast<float>(value);
        }

        auto identifier(const toml::table& table, const char* key) -> std::uint64_t
        {
            const auto text = required<std::string>(table, key);
            std::uint64_t result = 0;
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
            if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
                throw std::runtime_error(std::string{"Save: invalid identifier "} + key);
            return result;
        }

        auto count(const toml::table& table, const char* key) -> std::uint32_t
        {
            const auto value = required<std::int64_t>(table, key);
            if (value < 0 || value > std::numeric_limits<std::uint32_t>::max())
                throw std::runtime_error(std::string{"Save: invalid counter "} + key);
            return static_cast<std::uint32_t>(value);
        }

        auto array(const toml::table& table, const char* key) -> const toml::array&
        {
            const auto* value = table[key].as_array();
            if (!value || value->size() > 10000)
                throw std::runtime_error(std::string{"Save: invalid array "} + key);
            return *value;
        }

        auto table_at(const toml::node& node) -> const toml::table&
        {
            const auto* value = node.as_table();
            if (!value)
                throw std::runtime_error("Save: expected a table");
            return *value;
        }

        auto vector(const toml::table& table, const char* key) -> glm::vec3
        {
            const auto& values = array(table, key);
            if (values.size() != 3)
                throw std::runtime_error(std::string{"Save: expected three coordinates for "} + key);
            glm::vec3 result;
            for (int i = 0; i < 3; ++i)
            {
                const auto value = values[i].value<double>();
                if (!value || !std::isfinite(*value) || std::abs(*value) > 1.0e6)
                    throw std::runtime_error(std::string{"Save: invalid coordinate in "} + key);
                result[i] = static_cast<float>(*value);
            }
            return result;
        }

        auto strings(const toml::table& table, const char* key) -> std::vector<std::string>
        {
            std::vector<std::string> result;
            for (const auto& node : array(table, key))
            {
                const auto value = node.value<std::string>();
                if (!value || value->empty() || std::ranges::find(result, *value) != result.end())
                    throw std::runtime_error(std::string{"Save: invalid or duplicate entry in "} + key);
                result.push_back(*value);
            }
            return result;
        }

        auto pack_strings(const std::vector<std::string>& values) -> toml::array
        {
            toml::array result;
            for (const auto& value : values)
                result.push_back(value);
            return result;
        }

        auto decode(const toml::table& table, bool visited = false) -> SavedGame
        {
            const auto version = required<std::int64_t>(table, "format_version");
            if (version != 1 && version != 2 && version != 3 && version != 4 && version != saved_game_format_version)
                throw std::runtime_error(
                    "Save: unsupported format version " + std::to_string(version) + "; expected "
                    + std::to_string(saved_game_format_version)
                );
            SavedGame save;
            save.level_fingerprint = identifier(table, "level_fingerprint");
            save.played_seconds = number(table, "played_seconds");
            save.flashlight = required<bool>(table, "flashlight");
            if (version >= 5 && table.contains("level_entry"))
            {
                save.level_entry = required<std::string>(table, "level_entry");
                if (save.level_entry.empty())
                    throw std::runtime_error("Save: empty level_entry");
            }
            // Old saves have no journal. Presentation-only malformed entries
            // must never make otherwise valid campaign progress unplayable.
            if (const auto* entries = table["instructions"].as_array())
                for (const auto& node : *entries)
                    if (const auto* item = node.as_table())
                    {
                        const auto id = (*item)["id"].value<std::string>();
                        const auto label = (*item)["label"].value<std::string>();
                        const auto text = (*item)["text"].value<std::string>();
                        if (id && label && text)
                            remember_instruction(
                                save.instructions,
                                {*id, *label, current_instruction_text(*id, *text)}
                            );
                    }
            // Optional visual state: older saves start with intact panes and no marks.
            if (const auto* panes = table["glass_panes"].as_array(); panes && panes->size() <= 8)
                for (const auto& node : *panes)
                    try
                    {
                        const auto& item = table_at(node);
                        GlassPaneSave pane;
                        pane.id = required<std::string>(item, "id");
                        pane.hits = count(item, "hits");
                        pane.age = number(item, "age", 0, glass_debris_lifetime);
                        if (pane.id.empty() || pane.hits > glass_break_hits
                            || std::ranges::any_of(save.glass_panes, [&](const auto& old) { return old.id == pane.id; }))
                            continue;
                        if (pane.hits == glass_break_hits)
                        {
                            const auto& shards = array(item, "shards");
                            if (shards.size() != glass_cell_count)
                                continue;
                            for (std::size_t i = 0; i < shards.size(); ++i)
                            {
                                const auto& shard = table_at(shards[i]);
                                pane.shards[i] = {vector(shard,"position"),vector(shard,"velocity"),
                                    vector(shard,"rotation"),vector(shard,"angular_velocity"),
                                    required<bool>(shard,"settled")};
                            }
                        }
                        save.glass_panes.push_back(std::move(pane));
                    }
                    catch (const std::runtime_error&) {} // Presentation is never a reason to reject a campaign save.
            if (const auto* marks = table["glass_marks"].as_array(); marks && marks->size() <= glass_mark_limit)
                for (const auto& node : *marks)
                    try
                    {
                        using RelayCore::physics::WorldObjectKind;
                        const auto& item = table_at(node);
                        const auto kind = static_cast<WorldObjectKind>(count(item, "kind"));
                        if (kind != WorldObjectKind::Solid && kind != WorldObjectKind::PropCollider
                            && kind != WorldObjectKind::GlassPane)
                            continue;
                        const auto normal = vector(item,"normal");
                        if (glm::dot(normal,normal) < .99F || glm::dot(normal,normal) > 1.01F)
                            continue;
                        save.glass_marks.push_back({
                            {0,0,vector(item,"position"),normal,RelayCore::SurfaceMaterial::Glass,
                             {kind,count(item,"index"),-1}},
                            number(item,"radius",.012F,.145F)});
                    }
                    catch (const std::runtime_error&) {}
            save.player.position = vector(table, "position");
            save.player.velocity = vector(table, "velocity");
            save.player.view_angles = {
                number(table, "yaw", -1.0e6F, 1.0e6F),
                number(table, "pitch", -1.55334306F, 1.55334306F)
            };
            save.player.grounded = required<bool>(table, "grounded");
            save.player.crouched = table.contains("crouched") && required<bool>(table, "crouched");
            auto& world = save.world;
            world.level_path = required<std::string>(table, "level_path");
            world.registry_signature = identifier(table, "registry_signature");
            world.simulation_tick = identifier(table, "simulation_tick");
            world.inventory_item_ids = strings(table, "inventory");
            world.activated_target_ids = strings(table, "activated");
            world.signaled_target_ids = strings(table, "signaled");
            world.mission = {
                required<bool>(table, "mission_active"),
                required<bool>(table, "completed"),
                count(table, "mission_step")
            };
            std::unordered_set<std::uint64_t> ids;
            for (const auto& node : array(table, "doors"))
            {
                const auto& entry = table_at(node);
                const auto id = identifier(entry, "id");
                const auto state = count(entry, "state");
                if (!ids.insert(id).second || state > 3)
                    throw std::runtime_error("Save: duplicate door or invalid door state");
                world.doors.push_back(
                    {id, number(entry, "fraction", 0, 1), static_cast<RelayCore::gameplay::DoorState>(state)}
                );
            }
            for (const auto& node : array(table, "triggers"))
            {
                const auto& entry = table_at(node);
                const auto id = identifier(entry, "id");
                if (!ids.insert(id).second)
                    throw std::runtime_error("Save: duplicate trigger");
                world.triggers.push_back({id, required<bool>(entry, "fired")});
            }
            for (const auto& node : array(table, "usables"))
            {
                const auto& entry = table_at(node);
                const auto id = identifier(entry, "id");
                if (!ids.insert(id).second)
                    throw std::runtime_error("Save: duplicate usable");
                world.usables.push_back({id, required<bool>(entry, "locked"), required<bool>(entry, "consumed")});
            }
            for (const auto& node : array(table, "turrets"))
            {
                const auto& entry = table_at(node);
                const auto index = count(entry, "entity");
                if (index > static_cast<std::uint32_t>(std::numeric_limits<int>::max()))
                    throw std::runtime_error("Save: turret entity index is out of range");
                world.turrets.push_back(
                    {static_cast<int>(index),
                     number(entry, "health"),
                     number(entry, "cooldown"),
                     number(entry, "warmup"),
                     required<bool>(entry, "enabled"),
                     required<bool>(entry, "destroyed"),
                     required<bool>(entry, "warming_up")}
                );
            }
            const auto* combat = table["combat"].as_table();
            if (!combat)
                throw std::runtime_error("Save: missing combat state");
            world.player_combat = {
                number(*combat, "health", 0, 100),
                number(*combat, "cooldown"),
                number(*combat, "hurt_flash"),
                number(*combat, "respawn"),
                required<bool>(*combat, "alive"),
                count(*combat, "shots_fired"),
                count(*combat, "shots_hit"),
                count(*combat, "kills"),
                count(*combat, "deaths"),
                number(*combat, "damage_dealt"),
                number(*combat, "damage_taken"),
                required<std::string>(*combat, "last_damage_source")
            };
            if (world.level_path.empty() || world.registry_signature == 0 || save.level_fingerprint == 0
                || world.player_combat.alive != (world.player_combat.health > 0))
                throw std::runtime_error("Save: inconsistent player or level state");
            if (version >= 4)
            {
                const auto weapon = required<std::string>(table, "selected_weapon");
                if (weapon == "precise")
                    world.selected_weapon = PlayerWeapon::Precise;
                else if (weapon == "shotgun"
                         && std::ranges::find(world.inventory_item_ids, shotgun_item_id)
                                != world.inventory_item_ids.end())
                    world.selected_weapon = PlayerWeapon::Shotgun;
                else
                    throw std::runtime_error("Save: invalid or unavailable selected_weapon");
            }
            if (version >= 5 && table.contains("containment"))
            {
                const auto& data = table_at(*table.get("containment"));
                const auto mode = count(data, "mode");
                if (mode > static_cast<unsigned>(GuardianMode::Contained))
                    throw std::runtime_error("Save: invalid Guardian mode");
                world.containment = ContainmentState{
                    vector(data, "position"),
                    vector(data, "strike_target"),
                    number(data, "timer", 0, 4),
                    number(data, "grip_fraction", 0, 1),
                    number(data, "capture_fraction", 0, 1),
                    static_cast<GuardianMode>(mode),
                    data.contains("yaw") ? number(data, "yaw", -3.142F, 3.142F) : 3.14159265F,
                    data.contains("recovery_at_capture") ? number(data, "recovery_at_capture", 0, 4) : 0
                };
            }
            if (version >= 3)
            {
                std::unordered_set<int> enemy_ids;
                for (const auto& node : array(table, "enemies"))
                {
                    const auto& data = table_at(node);
                    EnemyState enemy;
                    const auto id = count(data, "entity");
                    const auto mode = count(data, "mode");
                    if (id > 100000 || mode > static_cast<unsigned>(EnemyMode::Lunging)
                        || !enemy_ids.insert(static_cast<int>(id)).second)
                        throw std::runtime_error("Save: invalid enemy identity or mode");
                    enemy.entity_index = static_cast<int>(id);
                    enemy.mode = static_cast<EnemyMode>(mode);
                    enemy.position = vector(data, "position");
                    enemy.last_seen = vector(data, "last_seen");
                    enemy.yaw = number(data, "yaw", -1.0e6F, 1.0e6F);
                    enemy.health = number(data, "health", 0, 1000);
                    enemy.timer = number(data, "timer", 0, 1);
                    enemy.vertical_speed = number(data, "vertical_speed", -20, 20);
                    if ((enemy.mode == EnemyMode::Dead) != (enemy.health == 0))
                        throw std::runtime_error("Save: inconsistent enemy health");
                    save.enemies.push_back(enemy);
                }
            }
            if (version >= 2)
            {
                const auto& levels = array(table, "visited_levels");
                if (levels.size() > 64 || (visited && !levels.empty()))
                    throw std::runtime_error("Save: invalid map history");
                std::unordered_set<std::string> paths{
                    std::filesystem::path(world.level_path).lexically_normal().generic_string()
                };
                for (const auto& node : levels)
                {
                    auto previous = decode(table_at(node), true);
                    if (!paths
                             .insert(
                                 std::filesystem::path(previous.world.level_path).lexically_normal().generic_string()
                             )
                             .second)
                        throw std::runtime_error("Save: duplicate map in history");
                    save.visited_levels.push_back(std::move(previous));
                }
            }
            return save;
        }
    } // namespace

    static auto compute_level_fingerprint(const RelayCore::BlockoutLevel& level, bool omit_audio_zone_stops)
        -> std::uint64_t
    {
        std::uint64_t hash = 14695981039346656037ULL;
        const auto bytes = [&](std::string_view value) {
            for (const unsigned char byte : value)
                hash = (hash ^ byte) * 1099511628211ULL;
            hash = (hash ^ 0xFFU) * 1099511628211ULL;
        };
        const auto scalar = [&](float value) {
            bytes(std::to_string(std::bit_cast<std::uint32_t>(value)));
        };
        const auto vec = [&](glm::vec3 value) {
            scalar(value.x);
            scalar(value.y);
            scalar(value.z);
        };
        bytes(std::to_string(level.solids.size()));
        for (const auto& solid : level.solids)
        {
            vec(solid.mins);
            vec(solid.maxs);
            vec(solid.tint);
            scalar(solid.brightness);
            bytes(std::to_string(static_cast<int>(solid.material)));
        }
        bytes(std::to_string(level.entities.size()));
        for (const auto& entity : level.entities)
        {
            bytes(entity.classname);
            vec(entity.origin);
            vec(entity.angles);
            bytes(entity.has_angles ? "1" : "0");
            std::vector<std::pair<std::string, std::string>> properties(
                entity.properties.begin(),
                entity.properties.end()
            );
            std::ranges::sort(properties);
            for (const auto& [key, value] : properties)
            {
                // Presentation does not change saved gameplay state.
                if (key == "panel_style" || key == "pickup_surface_y"
                    || (entity.classname == "gameplay_entity" && key == "door_visual"
                        && entity.properties.contains("kind") && entity.properties.at("kind") == "door")
                    || (entity.classname == "gameplay_entity" && key == "vent_on_cycle")
                    || (entity.classname == "world_effect" && key == "audio_forward_offset")
                    || (entity.classname == "render_light" && key == "status_target")
                    || (omit_audio_zone_stops && entity.classname == "audio_zone" && key == "stop_target"))
                    continue;
                bytes(key);
                bytes(fingerprint_identity_text(entity, key, value));
            }
        }
        return hash;
    }

    auto fingerprint_level(const RelayCore::BlockoutLevel& level) -> std::uint64_t
    {
        // These exact presentation-only revisions add static signs (and remove
        // two unsupported notices in the settling hall and five old power route decals). No saved object,
        // collider, transition, or authored gameplay state is changed.
        const auto fingerprint = compute_level_fingerprint(level, false);
        switch (fingerprint)
        {
            case 13138645336496989894ULL:
                return 5815741620657459764ULL;  // Meridian power signage
            case 14682582332273107472ULL:
                return 12730800720740083874ULL; // Shadowgraph transport clearance
            case 3691971693563973082ULL:
                return 12730800720740083874ULL; // Meridian intake signage
            case 997880308414370444ULL:
                return 9118057716889797198ULL;  // Meridian pump signage
            case 9686507178727407813ULL:
                return 14759400666536887879ULL; // Meridian settling signage
            case 5651836967527246421ULL:
                return 17360913367194296462ULL; // Pump controls and lock lighting
            default:
                return fingerprint;
        }
    }

    // G-043 moved two initial enemy positions and the laboratory waypoints.
    // Existing snapshots own enemy positions and retain the same object identities.
    static constexpr std::uint64_t containment_before_encounter_pass = 4279632659466838497ULL;
    static constexpr std::uint64_t containment_after_encounter_pass = 2138242597752017864ULL;
    static constexpr std::uint64_t containment_with_service_entrance = 1727371030823229520ULL;
    static constexpr std::uint64_t containment_with_observation = 6527226507166082837ULL;
    static constexpr std::uint64_t lab_before_airlock = 9229601518091353902ULL;
    static constexpr std::uint64_t lab_with_airlock = 14749576425127799254ULL;
    static constexpr std::uint64_t intake_before_workshop_dressing = 15807246144113286635ULL;
    static constexpr std::uint64_t intake_before_receiving_hall = 9298560201205353421ULL;
    static constexpr std::uint64_t intake_with_receiving_hall = 11221346971171919501ULL;
    static constexpr std::uint64_t intake_with_light_bench = 761091978289729387ULL;
    static constexpr std::uint64_t intake_with_carriage = 12977937808967399950ULL;
    static constexpr std::uint64_t pump_before_campaign = 9282882850539547578ULL;
    static constexpr std::uint64_t pump_with_campaign = 14381289495629835265ULL;
    static constexpr std::uint64_t pump_with_gallery = 185008214727115226ULL;
    static constexpr std::uint64_t pump_with_priming = 1474642022333991540ULL;
    static constexpr std::uint64_t pump_with_screen = 3996587296208963089ULL;
    static constexpr std::uint64_t pump_with_settling_exit = 8214607868891669364ULL;
    static constexpr std::uint64_t settling_before_water = 6945934273387386628ULL;
    static constexpr std::uint64_t settling_with_water = 11323314834061785801ULL;
    static constexpr std::uint64_t settling_water_optics = 12516059229507796529ULL;
    static constexpr std::uint64_t settling_hydraulic = 498376565409360375ULL;
    static constexpr std::uint64_t settling_no_floating_fixtures = 3606198226235919952ULL;

    // P0 portal caps and the retaining-wall barrier correction preserve every
    // persistent object's authored source position and its inventory/door state.
    // Resolve only these exact successor fingerprints through the existing migrations.
    static constexpr std::uint64_t intake_with_portal_cap = 12526593884006890486ULL;
    static constexpr std::uint64_t intake_with_safe_portal = 15029036863882876956ULL;
    static constexpr std::uint64_t intake_with_optical_fixtures = 12730800720740083874ULL;
    static constexpr std::uint64_t pump_with_balcony = 17360913367194296462ULL;
    static constexpr std::uint64_t pump_with_service_finish = 5715940653288910421ULL;
    static constexpr std::uint64_t pump_with_observation = 14914738226502413271ULL;
    static constexpr std::uint64_t pump_with_glass = 9555918051794973106ULL;
    static constexpr std::uint64_t pump_with_lower_starter = 2674806887197688487ULL;
    static constexpr std::uint64_t pump_with_safe_portals = 9118057716889797198ULL;
    static constexpr std::uint64_t settling_with_safe_portals = 14759400666536887879ULL;

    static auto layout_before_portal_rework(const std::uint64_t fingerprint) noexcept -> std::uint64_t
    {
        switch (fingerprint)
        {
            case intake_with_portal_cap:
            case intake_with_safe_portal:
            case intake_with_optical_fixtures:
                return intake_with_carriage;
            case pump_with_glass:
            case pump_with_observation:
            case pump_with_service_finish:
            case pump_with_balcony:
            case pump_with_lower_starter:
            case pump_with_safe_portals:
                return pump_with_settling_exit;
            case settling_with_safe_portals:
                return settling_no_floating_fixtures;
            default:
                return fingerprint;
        }
    }

    auto repaired_portal_position(
        const RelayCore::BlockoutLevel& level, const glm::vec3 position, const std::uint64_t saved_fingerprint
    )
        -> std::optional<glm::vec3>
    {
        // A save made on the now-inaccessible scenery side of a failed exit must
        // resume at the matching playable entrance, not behind the new bulkhead.
        switch (fingerprint_level(level))
        {
            case intake_with_portal_cap:
            case intake_with_safe_portal:
            case intake_with_optical_fixtures:
                if (position.z > 6.65F)
                    return glm::vec3{0, .01F, 5.35F};
                break;
            case pump_with_glass:
            case pump_with_observation:
            case pump_with_service_finish:
                // The preceding two-tier hall already has the stairs and gates.
                // Preserve its valid positions; generic collision repair clears
                // positions inside the three new perimeter equipment banks.
                if (saved_fingerprint == pump_with_balcony || saved_fingerprint == pump_with_service_finish
                    || saved_fingerprint == pump_with_observation)
                {
                    if (position.z > 10.65F)
                        return glm::vec3{0, .01F, 9.F};
                    if (position.z < -10.65F)
                        return glm::vec3{0, 2.21F, -9.1F};
                    break;
                }
                [[fallthrough]];
            case pump_with_balcony:
                if (position.z > 10.65F)
                    return glm::vec3{0, .01F, 9.F};
                // Old checkpoints in the rebuilt approach, pump beds or removed rear flight.
                if ((position.z < -.1F && position.y < 2.2F) || (position.x < -3.3F && position.z > 2.6F)
                    || (position.x > 5.F && position.z > 3.65F))
                    return glm::vec3{0, 2.21F, -9.1F};
                if (position.x > 8.24F && position.x < 9.06F && position.z < 1.13F && position.y < 2.F)
                    return glm::vec3{8.F, .01F, 1.5F};
                break;
            case pump_with_lower_starter:
                // The former aisle and two service bays now contain fixed equipment.
                if (position.z > -.65F && position.z < .17F && position.x < 3.31F)
                    return glm::vec3{0, .01F, -1.65F};
                if (position.x > 2.69F && position.x < 5.93F && position.z > 2.33F && position.z < 3.19F)
                    return glm::vec3{4.25F, .01F, 1.55F};
                if (position.y < 2.F && position.x > 8.24F && position.x < 9.06F && position.z > .31F
                    && position.z < 1.13F)
                    return glm::vec3{8.F, .01F, 1.5F};
                [[fallthrough]];
            case pump_with_safe_portals:
                if (position.z < -4.65F)
                    return glm::vec3{0, .01F, -3.2F};
                if (position.z > 10.65F)
                    return glm::vec3{0, .01F, 9.F};
                break;
            case settling_with_safe_portals:
                if (position.z < -6.23F)
                    return glm::vec3{0, .01F, -3.2F};
                if (position.z > 31.08F)
                    return glm::vec3{0, .01F, 29.4F};
                // The former side-wall gap reached an isolated under-deck pocket.
                // Resume on the upper approach even if the saved grille is closed.
                if (position.y < -.3F && position.z > 23.85F && std::abs(position.x) > 2.F)
                    return glm::vec3{0, .01F, 5.55F};
                break;
            default:
                break;
        }
        return std::nullopt;
    }

    // Exact pairs only. A subsequent edit to either layout must be reviewed separately.
    static constexpr struct {
        std::uint64_t previous;
        std::uint64_t current;
    } campaign_layouts[] = {
        {11799253273604179606ULL, 16042443374720053412ULL}, // Power
        {intake_before_workshop_dressing, intake_with_receiving_hall},
        {intake_before_receiving_hall, intake_with_receiving_hall},
        {intake_before_workshop_dressing, intake_with_light_bench},
        {intake_before_receiving_hall, intake_with_light_bench},
        {intake_with_receiving_hall, intake_with_light_bench},
        {intake_before_workshop_dressing, intake_with_carriage},
        {intake_before_receiving_hall, intake_with_carriage},
        {intake_with_receiving_hall, intake_with_carriage},
        {intake_with_light_bench, intake_with_carriage},
        {pump_before_campaign, pump_with_campaign},
        {pump_before_campaign, pump_with_priming},
        {pump_with_campaign, pump_with_priming},
        {pump_with_gallery, pump_with_priming},
        {pump_before_campaign, pump_with_screen},
        {pump_with_campaign, pump_with_screen},
        {pump_with_gallery, pump_with_screen},
        {pump_with_priming, pump_with_screen},
        {pump_before_campaign, pump_with_settling_exit},
        {pump_with_campaign, pump_with_settling_exit},
        {pump_with_gallery, pump_with_settling_exit},
        {pump_with_priming, pump_with_settling_exit},
        {17864894255063530332ULL, 16514163584248020625ULL}, // Relay
        {6779909512412172717ULL, 6164626893101828113ULL},   // Transfer
        {17421471189822303845ULL, 7444029618031370344ULL},  // Cooling
        {lab_before_airlock, lab_with_airlock},
        {containment_with_service_entrance, containment_with_observation},
        {containment_before_encounter_pass, containment_with_observation},
        {containment_after_encounter_pass, containment_with_observation},
    };

    auto match_saved_level(const RelayCore::BlockoutLevel& level, std::uint64_t expected) -> LevelMatch
    {
        const auto fingerprint = fingerprint_level(level);
        if (fingerprint == expected)
            return LevelMatch::Compatible;
        const auto current = layout_before_portal_rework(fingerprint);
        const bool repaired = current != fingerprint;
        const bool intake_visual_successor =
            fingerprint == intake_with_optical_fixtures
            && (expected == intake_with_safe_portal || expected == intake_with_portal_cap);
        if (fingerprint == pump_with_glass && expected == pump_with_observation)
            return LevelMatch::CampaignLayout;
        if ((fingerprint == pump_with_observation || fingerprint == pump_with_glass)
            && (expected == pump_with_service_finish || expected == pump_with_balcony
                || expected == pump_with_lower_starter || expected == pump_with_safe_portals))
            return LevelMatch::CampaignLayout;
        if (fingerprint == pump_with_service_finish
            && (expected == pump_with_balcony || expected == pump_with_lower_starter || expected == pump_with_safe_portals))
            return LevelMatch::CampaignLayout;
        if (fingerprint == pump_with_balcony
            && (expected == pump_with_lower_starter || expected == pump_with_safe_portals))
            return LevelMatch::CampaignLayout;
        if (fingerprint == pump_with_lower_starter && expected == pump_with_safe_portals)
            return LevelMatch::CampaignLayout;
        if (repaired
            && (current == expected || intake_visual_successor
                || (fingerprint == intake_with_safe_portal && expected == intake_with_portal_cap)))
            return LevelMatch::CampaignLayout;
        if (std::ranges::any_of(campaign_layouts, [&](auto pair) {
                return pair.previous == expected && pair.current == current;
            }))
            return LevelMatch::CampaignLayout;
        if (current == expected || (current == settling_with_water && expected == settling_before_water)
            || (current == settling_water_optics
                && (expected == settling_before_water || expected == settling_with_water))
            || (current == settling_hydraulic
                && (expected == settling_before_water || expected == settling_with_water
                    || expected == settling_water_optics))
            || (current == settling_no_floating_fixtures
                && (expected == settling_before_water || expected == settling_with_water
                    || expected == settling_water_optics || expected == settling_hydraulic))
            || (current == pump_with_settling_exit && expected == pump_with_screen)
            || (current == containment_after_encounter_pass && expected == containment_before_encounter_pass)
            || (current == containment_with_service_entrance
                && (expected == containment_before_encounter_pass || expected == containment_after_encounter_pass)))
            return repaired ? LevelMatch::CampaignLayout : LevelMatch::Compatible;
        // An older version of the same map may predate its audio-only stop gate.
        const bool has_audio_gate = std::ranges::any_of(level.entities, [](const auto& entity) {
            return entity.classname == "audio_zone" && entity.properties.contains("stop_target");
        });
        return has_audio_gate && compute_level_fingerprint(level, true) == expected ? LevelMatch::Compatible
                                                                                    : LevelMatch::Incompatible;
    }

    auto remap_lab_airlock(
        const RelayCore::BlockoutLevel& level,
        const RuntimeObjectRegistry& registry,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const SavedGame& save
    ) -> std::optional<RuntimeLevelSnapshot>
    {
        if (save.level_fingerprint != lab_before_airlock || fingerprint_level(level) != lab_with_airlock)
            return std::nullopt;

        // IDs include the actual installation path. Rebuild the old single-terminal registry there.
        RuntimeObjectRegistry previous;
        previous.build(level, {}, {}, usables);
        const auto* door = registry.find_door(0);
        const auto& world = save.world;
        const bool isolated =
            std::ranges::find(world.activated_target_ids, "b17_isolated") != world.activated_target_ids.end();
        if (!door || door->name != "b17_isolated" || previous.signature() != world.registry_signature
            || !world.doors.empty() || world.usables.size() != 1 || !previous.find(world.usables.front().runtime_id)
            || world.usables.front().consumed != isolated
            || (world.mission.completed ? !isolated || world.mission.current_step != 2 : world.mission.current_step >= 2
            ))
            throw std::runtime_error("Сохранение B-17 не соответствует прежнему состоянию изолятора.");

        auto updated = world;
        updated.registry_signature = registry.signature();
        using RelayCore::gameplay::DoorState;
        updated.doors.push_back({door->id, isolated ? 1.F : 0.F, isolated ? DoorState::Open : DoorState::Closed});
        if (updated.mission.completed)
            ++updated.mission.current_step; // The old mission ended at the isolator.
        return updated;
    }

    auto remap_pump_priming(
        const RelayCore::BlockoutLevel& level,
        const RuntimeObjectRegistry& registry,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const SavedGame& save
    ) -> std::optional<RuntimeLevelSnapshot>
    {
        const bool from_gallery = save.level_fingerprint == pump_with_gallery;
        const bool from_priming = save.level_fingerprint == pump_with_priming;
        const auto current = layout_before_portal_rework(fingerprint_level(level));
        const bool to_screen = current == pump_with_screen || current == pump_with_settling_exit;
        if ((!from_gallery && !from_priming && save.level_fingerprint != pump_before_campaign
             && save.level_fingerprint != pump_with_campaign)
            || (current != pump_with_priming && !to_screen) || (from_priming && !to_screen))
            return std::nullopt;

        const auto incompatible = [] {
            return std::runtime_error("Сохранение насосной не соответствует прежним органам управления.");
        };
        const auto& world = save.world;
        if (doors.size() != (to_screen ? 3U : 2U) || usables.size() != (to_screen ? 12U : 11U))
            throw incompatible();
        if (from_priming)
        {
            RuntimeObjectRegistry previous;
            previous.build(level, doors.first(2), {}, usables.first(11));
            if (world.registry_signature != previous.signature() || world.doors.size() != 2
                || world.usables.size() != 11)
                throw incompatible();
            auto updated = world;
            updated.registry_signature = registry.signature();
            updated.doors.push_back({registry.find_door(2)->id, 0.F, RelayCore::gameplay::DoorState::Closed});
            updated.usables.push_back({registry.find_usable(11)->id, false, false});
            return updated;
        }
        if (world.doors.size() != 1 || world.usables.size() != 2)
            throw incompatible();

        auto predecessor = level;
        using RelayCore::gameplay::DoorState;
        // The two stock starter controls and exit door retain their respective storage indices.
        predecessor.entity_sources.at(doors[0].authored_entity_index).line = from_gallery ? 75 : 71;
        predecessor.entity_sources.at(usables[0].authored_entity_index).line = from_gallery ? 83 : 79;
        predecessor.entity_sources.at(usables[1].authored_entity_index).line = from_gallery ? 98 : 94;
        RuntimeObjectRegistry previous;
        previous.build(predecessor, doors.first(1), {}, usables.first(2));
        if (previous.signature() != world.registry_signature)
            throw incompatible();

        auto updated = world;
        const auto rebind = [&](auto& entries, auto find_current) {
            for (auto& entry : entries)
            {
                const auto* original = previous.find(entry.runtime_id);
                const auto* current = original ? (registry.*find_current)(original->storage_index) : nullptr;
                if (!current || current->kind != original->kind || current->name != original->name)
                    throw incompatible();
                entry.runtime_id = current->id;
            }
        };
        rebind(updated.doors, &RuntimeObjectRegistry::find_door);
        rebind(updated.usables, &RuntimeObjectRegistry::find_usable);
        updated.registry_signature = registry.signature();
        const bool running =
            std::ranges::find(world.activated_target_ids, "pump_running") != world.activated_target_ids.end();
        updated.doors.push_back(
            {registry.find_door(1)->id, running ? 1.F : 0.F, running ? DoorState::Open : DoorState::Closed}
        );
        if (to_screen)
            updated.doors.push_back({registry.find_door(2)->id, 0.F, DoorState::Closed});
        for (std::size_t i = 2; i < usables.size(); ++i)
            updated.usables.push_back({registry.find_usable(i)->id, false, false});
        if (running)
        {
            for (const char* target :
                 {"pump_i_inlet", "pump_i_primed", "pump_i_started", "pump_ii_primed", "pump_ii_started"})
                updated.activated_target_ids.emplace_back(target);
        }
        return updated;
    }

    auto remap_settling_hydraulic(
        const RelayCore::BlockoutLevel& level,
        const RuntimeObjectRegistry& registry,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const SavedGame& save
    ) -> std::optional<RuntimeLevelSnapshot>
    {
        const auto current = layout_before_portal_rework(fingerprint_level(level));
        const bool fixtures_changed = current == settling_no_floating_fixtures;
        const bool had_valves = save.level_fingerprint == settling_hydraulic;
        if ((current != settling_hydraulic && !fixtures_changed)
            || (save.level_fingerprint != settling_before_water && save.level_fingerprint != settling_with_water
                && save.level_fingerprint != settling_water_optics && !(fixtures_changed && had_valves)))
            return std::nullopt;
        const auto incompatible = [] {
            return std::runtime_error("Сохранение отстойника не соответствует прежним приводам.");
        };
        if (doors.size() < 2 || doors[doors.size() - 2].name != "settling_valve_west"
            || doors.back().name != "settling_valve_east")
            throw incompatible();
        auto authored = level;
        if (fixtures_changed)
        {
            // Runtime IDs also contain the source line. The three removed fixture_depth
            // lines preceded the authored controls; reconstruct only the exact old layout.
            std::uint32_t removed = 0;
            for (std::size_t i = 0; i < authored.entities.size(); ++i)
            {
                auto& source = authored.entity_sources.at(i);
                if (source.valid())
                    source.line += removed;
                const auto& entity = authored.entities[i];
                if (entity.classname == "render_light" && entity.origin.y == -.75F && entity.origin.z == 12.F
                    && entity.properties.contains("fixture_width") && entity.properties.at("fixture_width") == "0")
                    ++removed;
            }
            if (removed != 3)
                throw incompatible();
        }
        const auto count = doors.size() - (had_valves ? 0 : 2);
        RuntimeObjectRegistry previous;
        previous.build(authored, doors.first(count), {}, usables);
        const auto& world = save.world;
        if (previous.signature() != world.registry_signature || world.doors.size() != count
            || world.usables.size() != usables.size() || !world.triggers.empty())
            throw incompatible();
        auto updated = world;
        updated.registry_signature = registry.signature();
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto* old_handle = previous.find_door(i);
            const auto* new_handle = registry.find_door(i);
            if (!old_handle || !new_handle)
                throw incompatible();
            const auto entry = std::ranges::find(updated.doors, old_handle->id, &RuntimeDoorSnapshot::runtime_id);
            if (entry == updated.doors.end())
                throw incompatible();
            entry->runtime_id = new_handle->id;
        }
        for (std::size_t i = 0; i < usables.size(); ++i)
        {
            const auto* old_handle = previous.find_usable(i);
            const auto* new_handle = registry.find_usable(i);
            if (!old_handle || !new_handle)
                throw incompatible();
            const auto entry = std::ranges::find(updated.usables, old_handle->id, &RuntimeUsableSnapshot::runtime_id);
            if (entry == updated.usables.end())
                throw incompatible();
            entry->runtime_id = new_handle->id;
        }
        if (had_valves)
            return updated;
        using RelayCore::gameplay::DoorState;
        int selected = 0;
        for (std::size_t i = 0; i < 2; ++i)
        {
            const auto name = i == 0 ? "settling_fill_west" : "settling_fill_east";
            const auto drive = std::ranges::find(doors, name, &RelayCore::gameplay::RuntimeDoor::name);
            if (drive == doors.end())
                throw incompatible();
            const auto* handle = previous.find_door(static_cast<std::size_t>(drive - doors.begin()));
            if (!handle)
                throw incompatible();
            const auto saved = std::ranges::find(world.doors, handle->id, &RuntimeDoorSnapshot::runtime_id);
            if (saved == world.doors.end())
                throw incompatible();
            const bool active = saved->state == DoorState::Opening || saved->state == DoorState::Open;
            if (active && ++selected > 1)
                throw incompatible();
            // The old save owns receiver displacement; the added sluice starts open for a running
            // transfer so Continue never discards the water already transferred.
            updated.doors.push_back(
                {registry.find_door(doors.size() - 2 + i)->id,
                 active ? 1.F : 0.F,
                 active ? DoorState::Open : DoorState::Closed}
            );
        }
        return updated;
    }

    auto remap_intake_layout(
        const RelayCore::BlockoutLevel& level,
        const RuntimeObjectRegistry& registry,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const SavedGame& save
    ) -> std::optional<SavedGame>
    {
        const bool from_light_bench = save.level_fingerprint == intake_with_light_bench;
        if (!from_light_bench && save.level_fingerprint != intake_before_workshop_dressing
            && save.level_fingerprint != intake_before_receiving_hall
            && save.level_fingerprint != intake_with_receiving_hall)
            return std::nullopt;
        const auto current = layout_before_portal_rework(fingerprint_level(level));
        if (current != intake_with_carriage && (from_light_bench || current != intake_with_light_bench))
            return std::nullopt;

        // The identities also include the source line, which moved as the rooms grew.
        const std::size_t previous_doors = from_light_bench ? 5 : 1;
        const std::size_t previous_usables = from_light_bench ? 7 : 2;
        const auto& world = save.world;
        const auto incompatible = [] {
            return std::runtime_error("Сохранение мастерской не соответствует прежнему составу оборудования.");
        };
        if (world.doors.size() != previous_doors || world.usables.size() != previous_usables
            || doors.size() < previous_doors || usables.size() < previous_usables)
            throw incompatible();
        auto predecessor = level;
        const bool from_before_receiving_hall =
            !from_light_bench && save.level_fingerprint != intake_with_receiving_hall;
        const std::array<std::uint32_t, 5> door_lines{from_before_receiving_hall ? 80U : 83U, 433, 434, 435, 436};
        const std::array<std::uint32_t, 7> usable_lines{
            from_before_receiving_hall ? 72U : 75U,
            from_before_receiving_hall ? 87U : 90U,
            438,
            439,
            440,
            441,
            442
        };
        const auto original_doors = doors.first(previous_doors);
        const auto original_usables = usables.first(previous_usables);
        const auto restore_lines = [&predecessor](const auto objects, const auto& lines) {
            for (std::size_t i = 0; i < objects.size(); ++i)
                predecessor.entity_sources.at(static_cast<std::size_t>(objects[i].authored_entity_index)).line =
                    lines[i];
        };
        restore_lines(original_doors, door_lines);
        restore_lines(original_usables, usable_lines);
        RuntimeObjectRegistry previous;
        previous.build(predecessor, original_doors, {}, original_usables);
        if (world.registry_signature != previous.signature())
            throw incompatible();

        auto remapped = save;
        auto& updated = remapped.world;
        const auto remap_ids = [&](auto& entries, const auto find_current) {
            for (auto& entry : entries)
            {
                const auto* original = previous.find(entry.runtime_id);
                const auto* object = original ? (registry.*find_current)(original->storage_index) : nullptr;
                if (!object || object->kind != original->kind || object->name != original->name)
                    throw incompatible();
                entry.runtime_id = object->id;
            }
        };
        remap_ids(updated.doors, &RuntimeObjectRegistry::find_door);
        remap_ids(updated.usables, &RuntimeObjectRegistry::find_usable);
        updated.registry_signature = registry.signature();
        const bool already_has_key =
            current == intake_with_carriage
            && std::ranges::find(world.inventory_item_ids, "service_key") != world.inventory_item_ids.end();
        for (const auto& handle : registry.objects())
        {
            if (handle.kind == RuntimeObjectKind::Door && handle.storage_index >= previous_doors)
            {
                const bool released =
                    already_has_key && (handle.name == "intake_carriage" || handle.name == "intake_office_shortcut");
                using RelayCore::gameplay::DoorState;
                updated.doors.push_back(
                    {handle.id, released ? 1.F : 0.F, released ? DoorState::Open : DoorState::Closed}
                );
            } else if ((handle.kind == RuntimeObjectKind::Pickup || handle.kind == RuntimeObjectKind::Usable)
                       && handle.storage_index >= previous_usables)
            {
                const bool used =
                    already_has_key && (handle.name == "intake_probe" || handle.name == "intake_office_latch");
                updated.usables.push_back({handle.id, false, used});
            }
        }
        if (already_has_key)
        {
            if (const auto* key = registry.find_usable(0))
            {
                const auto pickup = std::ranges::find(updated.usables, key->id, &RuntimeUsableSnapshot::runtime_id);
                if (pickup != updated.usables.end())
                    pickup->consumed = true;
            }
        } else if (current == intake_with_carriage)
        {
            // The former office could be entered before collecting the key. Resume on the track
            // side if the new carriage would leave that player locked between both exits.
            const auto position = remapped.player.position;
            if (position.x > 1.2F && position.z >= -18.34F && position.z <= -8.4F)
            {
                remapped.player.position = {3.15F, .01F, -19.75F};
                remapped.player.velocity = {};
            }
        }
        return remapped;
    }

    auto remap_pre_g023_containment_save(const LevelSession& session, const SavedGame& save) -> std::optional<SavedGame>
    {
        // bda3ae6 → 5d450fe changed only lights, ambience and fans in the stock map.
        // The insertion shifted the authored location of containment_fire, not its gameplay identity.
        constexpr std::uint64_t predecessor_fingerprint = 5536036153648614057ULL;
        constexpr std::uint32_t predecessor_panel_line = 592;
        constexpr std::uint32_t updated_panel_line = 638;
        if (save.level_fingerprint != predecessor_fingerprint || !save.world.containment
            || save.world.level_path != session.level_path.string()
            || session.level_path != RelayCore::core::asset_path("levels/containment_loop.toml").lexically_normal())
            return std::nullopt;

        const auto incompatible = [] {
            return std::runtime_error("Не удалось восстановить прежний прогресс главы сдерживания: "
                                      "уровень или его объекты не совпадают. Сохранение не изменено.");
        };
        const auto current_fingerprint = fingerprint_level(session.level);
        if (current_fingerprint == predecessor_fingerprint)
            return std::nullopt; // The original map can still restore its original snapshot without translation.
        if ((current_fingerprint != containment_before_encounter_pass
             && current_fingerprint != containment_after_encounter_pass
             && current_fingerprint != containment_with_service_entrance
             && current_fingerprint != containment_with_observation)
            || !std::ranges::equal(
                save.enemies,
                session.enemies,
                std::ranges::equal_to{},
                &EnemyState::entity_index,
                [](const RuntimeEnemy& enemy) {
                    return enemy.state.entity_index;
                }
            )
            || !std::ranges::equal(
                save.world.turrets,
                session.combat.turrets,
                std::ranges::equal_to{},
                &RuntimeTurretSnapshot::authored_entity_index,
                &RelayCore::gameplay::RuntimeTurret::authored_entity_index
            ))
            throw incompatible();

        const auto after = session.runtime_registry.objects();
        const auto panel = std::ranges::find(after, "containment_fire", &RuntimeObjectHandle::name);
        if (panel == after.end() || panel->kind != RuntimeObjectKind::Usable || panel->source_bucket != "direct"
            || panel->source_file_path != save.world.level_path || panel->source_line != updated_panel_line
            || panel->source_column != 1 || panel->authored_entity_index < 0
            || static_cast<std::size_t>(panel->authored_entity_index) >= session.level.entity_sources.size())
            throw incompatible();

        auto predecessor = session.level;
        predecessor.entity_sources[static_cast<std::size_t>(panel->authored_entity_index)].line =
            predecessor_panel_line;
        RuntimeObjectRegistry legacy_registry;
        legacy_registry.build(predecessor, session.doors, session.triggers, session.usables);
        const auto before = legacy_registry.objects();
        if (legacy_registry.signature() != save.world.registry_signature || before.size() != after.size())
            throw incompatible();
        for (std::size_t i = 0; i < before.size(); ++i)
        {
            if (before[i].kind != after[i].kind || before[i].storage_index != after[i].storage_index
                || ((before[i].id != after[i].id) != (&after[i] == &*panel)))
                throw incompatible();
        }

        auto remapped = save;
        std::unordered_set<RuntimeObjectId> seen;
        const auto remap = [&](auto& entries, RuntimeObjectKind kind) {
            for (auto& entry : entries)
            {
                const auto* object = legacy_registry.find(entry.runtime_id);
                if (!object || !seen.insert(entry.runtime_id).second
                    || (object->kind != kind
                        && !(kind == RuntimeObjectKind::Usable && object->kind == RuntimeObjectKind::Pickup)))
                    return false;
                entry.runtime_id = after[static_cast<std::size_t>(object - before.data())].id;
            }
            return true;
        };
        if (!remap(remapped.world.doors, RuntimeObjectKind::Door)
            || !remap(remapped.world.triggers, RuntimeObjectKind::Trigger)
            || !remap(remapped.world.usables, RuntimeObjectKind::Usable) || seen.size() != before.size())
            throw incompatible();
        // Only the panel identity has been migrated. Keep the post-G023 layout so the
        // normal restore path still checks for equipment occupying the old position.
        remapped.level_fingerprint = containment_before_encounter_pass;
        remapped.world.registry_signature = session.runtime_registry.signature();
        return remapped;
    }

    auto load_saved_game(const std::filesystem::path& path) -> SavedGame
    {
        if (std::filesystem::file_size(path) > 1024 * 1024)
            throw std::runtime_error("Save exceeds the 1 MiB size limit");
        return decode(toml::parse_file(path.string()));
    }

    static auto encode(const SavedGame& save, bool visited = false) -> toml::table
    {
        if (save.visited_levels.size() > 64 || (visited && !save.visited_levels.empty()))
            throw std::runtime_error("Save: invalid map history");
        const auto& world = save.world;
        const auto& player = save.player;
        const auto& combat = world.player_combat;
        if (world.selected_weapon != PlayerWeapon::Precise && world.selected_weapon != PlayerWeapon::Shotgun)
            throw std::runtime_error("Save: invalid selected_weapon");
        toml::table table{
            {"format_version", saved_game_format_version},
            {"selected_weapon", world.selected_weapon == PlayerWeapon::Shotgun ? "shotgun" : "precise"},
            {"level_path", world.level_path},
            {"level_fingerprint", std::to_string(save.level_fingerprint)},
            {"registry_signature", std::to_string(world.registry_signature)},
            {"simulation_tick", std::to_string(world.simulation_tick)},
            {"played_seconds", save.played_seconds},
            {"flashlight", save.flashlight},
            {"position", toml::array{player.position.x, player.position.y, player.position.z}},
            {"velocity", toml::array{player.velocity.x, player.velocity.y, player.velocity.z}},
            {"yaw", player.view_angles.x},
            {"pitch", player.view_angles.y},
            {"grounded", player.grounded},
            {"crouched", player.crouched},
            {"inventory", pack_strings(world.inventory_item_ids)},
            {"activated", pack_strings(world.activated_target_ids)},
            {"signaled", pack_strings(world.signaled_target_ids)},
            {"mission_active", world.mission.active},
            {"completed", world.mission.completed},
            {"mission_step", world.mission.current_step},
            {"combat",
             toml::table{
                 {"health", combat.health},
                 {"cooldown", combat.weapon_cooldown_remaining_seconds},
                 {"hurt_flash", combat.hurt_flash_remaining_seconds},
                 {"respawn", combat.respawn_remaining_seconds},
                 {"alive", combat.alive},
                 {"shots_fired", combat.shots_fired},
                 {"shots_hit", combat.shots_hit},
                 {"kills", combat.kills},
                 {"deaths", combat.deaths},
                 {"damage_dealt", combat.damage_dealt},
                 {"damage_taken", combat.damage_taken},
                 {"last_damage_source", combat.last_damage_source}
             }}
        };
        if (world.containment)
        {
            const auto& state = *world.containment;
            table.insert(
                "containment",
                toml::table{
                    {"position", toml::array{state.position.x, state.position.y, state.position.z}},
                    {"strike_target", toml::array{state.strike_target.x, state.strike_target.y, state.strike_target.z}},
                    {"timer", state.timer},
                    {"grip_fraction", state.grip_fraction},
                    {"capture_fraction", state.capture_fraction},
                    {"yaw", state.yaw},
                    {"recovery_at_capture", state.recovery_at_capture},
                    {"mode", static_cast<int>(state.mode)}
                }
            );
        }
        toml::array enemy_data;
        for (const auto& enemy : save.enemies)
            enemy_data.push_back(toml::table{
                {"entity", enemy.entity_index},
                {"mode", static_cast<int>(enemy.mode)},
                {"position", toml::array{enemy.position.x, enemy.position.y, enemy.position.z}},
                {"last_seen", toml::array{enemy.last_seen.x, enemy.last_seen.y, enemy.last_seen.z}},
                {"yaw", enemy.yaw},
                {"health", enemy.health},
                {"timer", enemy.timer},
                {"vertical_speed", enemy.vertical_speed}
            });
        table.insert("enemies", std::move(enemy_data));
        toml::array doors, triggers, usables, turrets;
        for (const auto& door : world.doors)
            doors.push_back(toml::table{
                {"id", std::to_string(door.runtime_id)},
                {"fraction", door.open_fraction},
                {"state", static_cast<int>(door.state)}
            });
        for (const auto& trigger : world.triggers)
            triggers.push_back(toml::table{{"id", std::to_string(trigger.runtime_id)}, {"fired", trigger.fired}});
        for (const auto& usable : world.usables)
            usables.push_back(toml::table{
                {"id", std::to_string(usable.runtime_id)},
                {"locked", usable.locked},
                {"consumed", usable.consumed}
            });
        for (const auto& turret : world.turrets)
            turrets.push_back(toml::table{
                {"entity", turret.authored_entity_index},
                {"health", turret.health},
                {"cooldown", turret.cooldown_remaining_seconds},
                {"warmup", turret.warmup_remaining_seconds},
                {"enabled", turret.enabled},
                {"destroyed", turret.destroyed},
                {"warming_up", turret.warming_up}
            });
        table.insert("doors", std::move(doors));
        table.insert("triggers", std::move(triggers));
        table.insert("usables", std::move(usables));
        table.insert("turrets", std::move(turrets));
        toml::array levels;
        for (const auto& previous : save.visited_levels)
            levels.push_back(encode(previous, true));
        table.insert("visited_levels", std::move(levels));
        if (!save.level_entry.empty())
            table.insert("level_entry", save.level_entry);
        if (!save.instructions.empty())
        {
            toml::array instructions;
            for (const auto& entry : save.instructions)
                instructions.push_back(toml::table{{"id", entry.id}, {"label", entry.label}, {"text", entry.text}});
            table.insert("instructions", std::move(instructions));
        }
        const auto pack_vec = [](glm::vec3 v) { return toml::array{v.x,v.y,v.z}; };
        if (!save.glass_panes.empty())
        {
            toml::array panes;
            for (const auto& pane : save.glass_panes)
            {
                toml::table item{{"id",pane.id},{"hits",static_cast<std::int64_t>(pane.hits)},{"age",pane.age}};
                if (pane.hits == glass_break_hits)
                {
                    toml::array shards;
                    for (const auto& shard : pane.shards)
                        shards.push_back(toml::table{
                            {"position",pack_vec(shard.position)},{"velocity",pack_vec(shard.velocity)},
                            {"rotation",pack_vec(shard.rotation)},{"angular_velocity",pack_vec(shard.angular_velocity)},
                            {"settled",shard.settled}});
                    item.insert("shards",std::move(shards));
                }
                panes.push_back(std::move(item));
            }
            table.insert("glass_panes",std::move(panes));
        }
        if (!save.glass_marks.empty())
        {
            toml::array marks;
            for (const auto& mark : save.glass_marks)
                marks.push_back(toml::table{
                    {"kind",static_cast<std::int64_t>(mark.hit.object.kind)},
                    {"index",static_cast<std::int64_t>(mark.hit.object.index)},
                    {"position",pack_vec(mark.hit.position)},{"normal",pack_vec(mark.hit.normal)},{"radius",mark.radius}});
            table.insert("glass_marks",std::move(marks));
        }
        return table;
    }

    void write_saved_game(const std::filesystem::path& path, const SavedGame& save)
    {
        const auto table = encode(save);
        static_cast<void>(decode(table));
        std::ostringstream serialized;
        serialized << table << '\n';
        if (serialized.str().size() > 1024 * 1024)
            throw std::runtime_error("Save exceeds the 1 MiB size limit");
        std::filesystem::create_directories(path.parent_path());
        auto temporary = path;
        temporary += ".tmp";
        {
            std::ofstream output{temporary, std::ios::binary | std::ios::trunc};
            output.exceptions(std::ios::badbit | std::ios::failbit);
            output << serialized.str();
            output.close();
        }
        std::filesystem::rename(temporary, path);
    }
} // namespace RelayGame
