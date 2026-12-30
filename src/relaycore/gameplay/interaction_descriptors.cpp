#include "relaycore/gameplay/interaction_descriptors.h"

#include "relaycore/core/profiling.h"
#include "relaycore/gameplay/entity_spawn_parsing.h"
#include "relaycore/world/blockout_level.h"

#include <algorithm>
#include <cctype>
#include <glm/common.hpp>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace RelayCore::gameplay
{
    namespace
    {
        enum class DescriptorEntityKind : std::uint8_t {
            Unknown,
            Door,
            Trigger,
            Usable,
            Panel,
            Pickup,
        };

        [[nodiscard]] auto make_centered_aabb(const glm::vec3& center, const glm::vec3& half_extents) -> physics::Aabb
        {
            return {center - half_extents, center + half_extents};
        }

        [[nodiscard]] auto descriptor_find_property(const EntitySpawnData& entity, std::string_view key)
            -> const std::string*
        {
            return detail::find_property(entity, key);
        }

        [[nodiscard]] auto
        descriptor_property_or(const EntitySpawnData& entity, std::string_view key, std::string fallback) -> std::string
        {
            return detail::property_or(entity, key, std::move(fallback));
        }

        [[nodiscard]] auto parse_door_visual(const EntitySpawnData& entity) -> DoorVisualKind
        {
            const auto style = descriptor_property_or(entity, "door_visual", "legacy");
            if (style == "legacy") return DoorVisualKind::Legacy;
            if (style == "leaf") return DoorVisualKind::Leaf;
            if (style == "plate") return DoorVisualKind::Plate;
            if (style == "carriage") return DoorVisualKind::Carriage;
            if (style == "barrier") return DoorVisualKind::Barrier;
            if (style == "grille") return DoorVisualKind::Grille;
            if (style == "suspended_blank") return DoorVisualKind::SuspendedBlank;
            throw std::runtime_error("Unknown door_visual: " + style);
        }

        [[nodiscard]] auto parse_entity_kind(const EntitySpawnData& entity) -> DescriptorEntityKind
        {
            const std::string* kind = descriptor_find_property(entity, "kind");
            if (kind == nullptr || kind->empty())
            {
                return DescriptorEntityKind::Unknown;
            }

            std::string normalized = *kind;
            std::ranges::transform(normalized, normalized.begin(), [](const unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });

            if (normalized == "door")
            {
                return DescriptorEntityKind::Door;
            }
            if (normalized == "trigger")
            {
                return DescriptorEntityKind::Trigger;
            }
            if (normalized == "usable")
            {
                return DescriptorEntityKind::Usable;
            }
            if (normalized == "panel" || normalized == "button")
            {
                return DescriptorEntityKind::Panel;
            }
            if (normalized == "terminal" || normalized == "console")
            {
                return DescriptorEntityKind::Panel;
            }
            if (normalized == "pickup" || normalized == "item" || normalized == "keycard")
            {
                return DescriptorEntityKind::Pickup;
            }
            return DescriptorEntityKind::Unknown;
        }

        [[nodiscard]] auto parse_usable_visual_kind(const EntitySpawnData& entity, const DescriptorEntityKind kind)
            -> UsableVisualKind
        {
            if (kind == DescriptorEntityKind::Panel)
            {
                return UsableVisualKind::Panel;
            }
            if (kind == DescriptorEntityKind::Pickup)
            {
                return UsableVisualKind::Pickup;
            }

            const std::string* value = descriptor_find_property(entity, "visual");
            if (value == nullptr || value->empty())
            {
                value = descriptor_find_property(entity, "style");
            }
            if (value == nullptr || value->empty())
            {
                return UsableVisualKind::None;
            }

            std::string normalized = *value;
            std::ranges::transform(normalized, normalized.begin(), [](const unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });

            if (normalized == "panel" || normalized == "button")
            {
                return UsableVisualKind::Panel;
            }
            if (normalized == "pickup" || normalized == "keycard" || normalized == "card")
            {
                return UsableVisualKind::Pickup;
            }
            return UsableVisualKind::None;
        }

        [[nodiscard]] auto descriptor_parse_float_property(const EntitySpawnData& entity, std::string_view key)
            -> std::optional<float>
        {
            return detail::parse_float_property(entity, key);
        }

        [[nodiscard]] auto descriptor_parse_vec3_property(const EntitySpawnData& entity, std::string_view key)
            -> std::optional<glm::vec3>
        {
            return detail::parse_vec3_property(entity, key);
        }

        [[nodiscard]] auto
        descriptor_parse_bool_property(const EntitySpawnData& entity, std::string_view key, const bool fallback) -> bool
        {
            return detail::parse_bool_property(entity, key, fallback);
        }

        [[nodiscard]] auto parse_usable_action_kind(const EntitySpawnData& entity, const DescriptorEntityKind kind)
            -> UsableActionKind
        {
            if (kind == DescriptorEntityKind::Pickup)
            {
                return UsableActionKind::PickupItem;
            }

            const std::string* value = descriptor_find_property(entity, "action");
            if (value == nullptr || value->empty())
            {
                value = descriptor_find_property(entity, "action_kind");
            }
            if (value == nullptr || value->empty())
            {
                return UsableActionKind::ActivateTarget;
            }

            std::string normalized = *value;
            std::ranges::transform(normalized, normalized.begin(), [](const unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });

            if (normalized == "signal" || normalized == "signal_target" || normalized == "signal-target")
            {
                return UsableActionKind::SignalTarget;
            }
            if (normalized == "activate_target" || normalized == "activate-target" || normalized == "activate")
            {
                return UsableActionKind::ActivateTarget;
            }
            if (normalized == "pickup" || normalized == "pickup_item" || normalized == "pickup-item")
            {
                return UsableActionKind::PickupItem;
            }

            return UsableActionKind::ActivateTarget;
        }

        [[nodiscard]] auto parse_trigger_action_kind(const EntitySpawnData& entity) -> TriggerActionKind
        {
            const std::string* value = descriptor_find_property(entity, "action");
            if (value == nullptr || value->empty())
            {
                value = descriptor_find_property(entity, "action_kind");
            }
            if (value == nullptr || value->empty())
            {
                return TriggerActionKind::ActivateTarget;
            }

            std::string normalized = *value;
            std::ranges::transform(normalized, normalized.begin(), [](const unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });

            if (normalized == "signal" || normalized == "signal_target" || normalized == "signal-target")
            {
                return TriggerActionKind::SignalTarget;
            }
            return TriggerActionKind::ActivateTarget;
        }

        [[nodiscard]] auto parse_usable_signal_action(const EntitySpawnData& entity) -> UsableSignalAction
        {
            const std::string* value = descriptor_find_property(entity, "signal_action");
            if (value == nullptr || value->empty())
            {
                value = descriptor_find_property(entity, "signal_response");
            }
            if (value == nullptr || value->empty())
            {
                return UsableSignalAction::None;
            }

            std::string normalized = *value;
            std::ranges::transform(normalized, normalized.begin(), [](const unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });

            if (normalized == "unlock")
            {
                return UsableSignalAction::Unlock;
            }
            if (normalized == "lock")
            {
                return UsableSignalAction::Lock;
            }
            if (normalized == "toggle_lock" || normalized == "toggle-lock" || normalized == "toggle")
            {
                return UsableSignalAction::ToggleLock;
            }

            return UsableSignalAction::None;
        }

        [[nodiscard]] auto parse_move_offset(const EntitySpawnData& entity, const glm::vec3& fallback) -> glm::vec3
        {
            if (const auto offset = descriptor_parse_vec3_property(entity, "move_offset"); offset.has_value())
            {
                return *offset;
            }

            const auto x = descriptor_parse_float_property(entity, "move_offset_x");
            const auto y = descriptor_parse_float_property(entity, "move_offset_y");
            const auto z = descriptor_parse_float_property(entity, "move_offset_z");
            if (!x.has_value() && !y.has_value() && !z.has_value())
            {
                return fallback;
            }

            return {
                x.value_or(0.0F),
                y.value_or(0.0F),
                z.value_or(0.0F),
            };
        }

        [[nodiscard]] auto parse_activation_policy(const EntitySpawnData& entity) -> DoorActivationPolicy
        {
            const std::string* value = descriptor_find_property(entity, "activation_mode");
            if (value == nullptr || value->empty())
            {
                value = descriptor_find_property(entity, "activation_policy");
            }
            if (value == nullptr || value->empty())
            {
                return DoorActivationPolicy::Toggle;
            }

            std::string normalized = *value;
            std::ranges::transform(normalized, normalized.begin(), [](const unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });

            if (normalized == "open_only" || normalized == "open-only" || normalized == "open")
            {
                return DoorActivationPolicy::OpenOnly;
            }
            return DoorActivationPolicy::Toggle;
        }

        [[nodiscard]] auto descriptor_bounds_width(const DoorDesc& door) -> float
        {
            return door.closed_bounds.maxs.x - door.closed_bounds.mins.x;
        }

        [[nodiscard]] auto descriptor_bounds_center(const physics::Aabb& bounds) -> glm::vec3
        {
            return (bounds.mins + bounds.maxs) * 0.5F;
        }

        [[nodiscard]] auto parse_centered_box_bounds(
            const EntitySpawnData& entity,
            const glm::vec3& fallback_size,
            const glm::vec3& min_size
        ) -> physics::Aabb
        {
            glm::vec3 size{
                descriptor_parse_float_property(entity, "width").value_or(fallback_size.x),
                descriptor_parse_float_property(entity, "height").value_or(fallback_size.y),
                descriptor_parse_float_property(entity, "depth")
                    .value_or(descriptor_parse_float_property(entity, "thickness").value_or(fallback_size.z)),
            };
            if (const auto compact_size = descriptor_parse_vec3_property(entity, "size"); compact_size.has_value())
            {
                size = *compact_size;
            }

            const glm::vec3 clamped_size{
                std::max(size.x, min_size.x),
                std::max(size.y, min_size.y),
                std::max(size.z, min_size.z),
            };
            return make_centered_aabb(entity.origin, clamped_size * 0.5F);
        }

        [[nodiscard]] auto parse_panel_mount_axis(const EntitySpawnData& entity) -> PanelMountAxis
        {
            const std::string* mount_axis_value = descriptor_find_property(entity, "mount_axis");
            if (mount_axis_value == nullptr || mount_axis_value->empty())
            {
                mount_axis_value = descriptor_find_property(entity, "panel_axis");
            }

            PanelMountAxis mount_axis = PanelMountAxis::Centered;
            if (mount_axis_value != nullptr && !mount_axis_value->empty())
            {
                std::string normalized = *mount_axis_value;
                std::ranges::transform(normalized, normalized.begin(), [](const unsigned char c) {
                    return static_cast<char>(std::tolower(c));
                });

                if (normalized == "x" || normalized == "+x" || normalized == "positive_x" || normalized == "pos_x")
                {
                    return PanelMountAxis::PositiveX;
                } else if (normalized == "-x" || normalized == "negative_x" || normalized == "neg_x"
                           || normalized == "minus_x")
                {
                    return PanelMountAxis::NegativeX;
                } else if (normalized == "z" || normalized == "+z" || normalized == "positive_z"
                           || normalized == "pos_z")
                {
                    return PanelMountAxis::PositiveZ;
                } else if (normalized == "-z" || normalized == "negative_z" || normalized == "neg_z"
                           || normalized == "minus_z")
                {
                    return PanelMountAxis::NegativeZ;
                } else
                {
                    throw std::runtime_error("Unsupported panel mount_axis value: " + *mount_axis_value);
                }
            }

            return mount_axis;
        }

        [[nodiscard]] auto parse_panel_bounds(const EntitySpawnData& entity, const PanelMountAxis mount_axis)
            -> physics::Aabb
        {
            constexpr float kWallMountClearance = 0.006F;

            glm::vec3 size{
                descriptor_parse_float_property(entity, "width").value_or(0.18F),
                descriptor_parse_float_property(entity, "height").value_or(0.42F),
                descriptor_parse_float_property(entity, "depth")
                    .value_or(descriptor_parse_float_property(entity, "thickness").value_or(0.12F)),
            };
            if (const auto compact_size = descriptor_parse_vec3_property(entity, "size"); compact_size.has_value())
            {
                size = *compact_size;
            }

            const float width = std::max(size.x, 0.05F);
            const float height = std::max(size.y, 0.05F);
            const float thickness = std::max(size.z, 0.03F);
            const float half_width = width * 0.5F;
            const float half_height = height * 0.5F;
            const float half_thickness = thickness * 0.5F;

            switch (mount_axis)
            {
                case PanelMountAxis::PositiveX:
                    return make_centered_aabb(
                        entity.origin + glm::vec3{half_thickness + kWallMountClearance, 0.0F, 0.0F},
                        glm::vec3{half_thickness, half_height, half_width}
                    );
                case PanelMountAxis::NegativeX:
                    return make_centered_aabb(
                        entity.origin - glm::vec3{half_thickness + kWallMountClearance, 0.0F, 0.0F},
                        glm::vec3{half_thickness, half_height, half_width}
                    );
                case PanelMountAxis::PositiveZ:
                    return make_centered_aabb(
                        entity.origin + glm::vec3{0.0F, 0.0F, half_thickness + kWallMountClearance},
                        glm::vec3{half_width, half_height, half_thickness}
                    );
                case PanelMountAxis::NegativeZ:
                    return make_centered_aabb(
                        entity.origin - glm::vec3{0.0F, 0.0F, half_thickness + kWallMountClearance},
                        glm::vec3{half_width, half_height, half_thickness}
                    );
                case PanelMountAxis::Centered:
                default:
                    return make_centered_aabb(entity.origin, glm::vec3{half_width, half_height, half_thickness});
            }
        }

        [[nodiscard]] auto parse_pickup_bounds(const EntitySpawnData& entity) -> physics::Aabb
        {
            return parse_centered_box_bounds(entity, glm::vec3{0.22F, 0.12F, 0.02F}, glm::vec3{0.08F, 0.05F, 0.01F});
        }
    } // namespace

    InteractionDescriptorBuilder::InteractionDescriptorBuilder(const BlockoutLevel& level) noexcept : level_(level) {}

    auto InteractionDescriptorBuilder::build() const -> InteractionDescriptorSet
    {
        return build({});
    }

    auto InteractionDescriptorBuilder::build(const std::string_view excluded_classname) const
        -> InteractionDescriptorSet
    {
        const auto kind_of = [excluded_classname](const EntitySpawnData& entity) {
            return !excluded_classname.empty() && entity.classname == excluded_classname ? DescriptorEntityKind::Unknown
                                                                                         : parse_entity_kind(entity);
        };
        InteractionDescriptorSet descriptors{};
        descriptors.doors.reserve(level_.entities.size());
        descriptors.triggers.reserve(level_.entities.size());
        descriptors.usables.reserve(level_.entities.size());

        std::size_t door_index = 0;
        for (std::size_t entity_index = 0; entity_index < level_.entities.size(); ++entity_index)
        {
            const EntitySpawnData& entity = level_.entities[entity_index];
            if (kind_of(entity) != DescriptorEntityKind::Door)
            {
                continue;
            }

            DoorDesc door{};
            door.authored_entity_index = static_cast<int>(entity_index);
            door.name = descriptor_property_or(entity, "targetname", "door_" + std::to_string(door_index++));

            glm::vec3 size{
                descriptor_parse_float_property(entity, "width").value_or(1.0F),
                descriptor_parse_float_property(entity, "height").value_or(2.0F),
                descriptor_parse_float_property(entity, "thickness").value_or(0.20F),
            };
            if (const auto compact_size = descriptor_parse_vec3_property(entity, "size"); compact_size.has_value())
            {
                size = *compact_size;
            }

            const float width = std::max(size.x, 0.1F);
            const float height = std::max(size.y, 0.1F);
            const float thickness = std::max(size.z, 0.05F);
            door.closed_bounds = make_centered_aabb(
                entity.origin + glm::vec3{0.0F, height * 0.5F, 0.0F},
                glm::vec3{width * 0.5F, height * 0.5F, thickness * 0.5F}
            );

            glm::vec3 open_offset{0.0F, 2.10F, 0.0F};
            if (const auto travel = descriptor_parse_float_property(entity, "travel_distance"); travel.has_value())
            {
                open_offset.y = *travel;
            }
            door.open_offset = parse_move_offset(entity, open_offset);
            door.move_speed = std::max(descriptor_parse_float_property(entity, "move_speed").value_or(1.5F), 0.01F);
            door.blocks_when_closed = descriptor_parse_bool_property(entity, "blocks_when_closed", true);
            door.moving_platform = descriptor_parse_bool_property(entity, "moving_platform", false);
            door.activation_policy = parse_activation_policy(entity);
            door.automatic_use = descriptor_parse_bool_property(entity, "automatic_use", true);
            door.visual = parse_door_visual(entity);
            descriptors.doors.push_back(std::move(door));
        }

        std::size_t use_index = 0;
        std::size_t pickup_index = 0;
        std::size_t trigger_index = 0;
        for (std::size_t entity_index = 0; entity_index < level_.entities.size(); ++entity_index)
        {
            const EntitySpawnData& entity = level_.entities[entity_index];
            const DescriptorEntityKind kind = kind_of(entity);
            if (kind == DescriptorEntityKind::Unknown || kind == DescriptorEntityKind::Door)
            {
                continue;
            }

            if (kind == DescriptorEntityKind::Usable || kind == DescriptorEntityKind::Panel
                || kind == DescriptorEntityKind::Pickup)
            {
                UsableDesc usable{};
                usable.authored_entity_index = static_cast<int>(entity_index);
                usable.name = descriptor_property_or(entity, "targetname", std::string{});
                usable.origin = entity.origin;
                usable.visual_kind = parse_usable_visual_kind(entity, kind);
                usable.panel_mount_axis = usable.visual_kind == UsableVisualKind::Panel ? parse_panel_mount_axis(entity)
                                                                                        : PanelMountAxis::Centered;
                usable.action_kind = parse_usable_action_kind(entity, kind);
                usable.vent_on_cycle = kind == DescriptorEntityKind::Panel
                                       && descriptor_parse_bool_property(entity, "vent_on_cycle", false);
                usable.signal_action = parse_usable_signal_action(entity);
                usable.use_radius = std::max(
                    descriptor_parse_float_property(entity, "use_radius")
                        .value_or(kind == DescriptorEntityKind::Pickup ? 1.40F : 1.75F),
                    0.25F
                );
                usable.locked = descriptor_parse_bool_property(entity, "starts_locked", false)
                                || descriptor_parse_bool_property(entity, "locked", false);
                std::istringstream links{descriptor_property_or(entity, "chain_targets", std::string{})};
                for (std::string target; links >> target;)
                    usable.chain_targets.push_back(std::move(target));
                usable.single_use = kind == DescriptorEntityKind::Pickup
                                    || descriptor_parse_bool_property(entity, "single_use", false)
                                    || descriptor_parse_bool_property(entity, "once", false);
                std::istringstream doors{descriptor_property_or(entity, "required_open_doors", std::string{})};
                for (std::string door; doors >> door;)
                    usable.required_open_doors.push_back(std::move(door));

                if (usable.action_kind == UsableActionKind::PickupItem)
                {
                    usable.item_id = descriptor_property_or(
                        entity,
                        "item_id",
                        descriptor_property_or(
                            entity,
                            "item",
                            descriptor_property_or(entity, "targetname", "item_" + std::to_string(pickup_index))
                        )
                    );
                    usable.item_name = descriptor_property_or(
                        entity,
                        "item_name",
                        descriptor_property_or(entity, "name", descriptor_property_or(entity, "label", "Предмет"))
                    );
                    usable.label = descriptor_property_or(entity, "label", "Взять: " + usable.item_name);
                    usable.success_message = descriptor_property_or(
                        entity,
                        "success_message",
                        descriptor_property_or(entity, "success_text", std::string{})
                    );
                    usable.chain_target = descriptor_property_or(
                        entity,
                        "chain_target",
                        descriptor_property_or(entity, "on_activate_target", std::string{})
                    );

                    if (usable.visual_kind == UsableVisualKind::Pickup)
                    {
                        usable.visual_bounds = parse_pickup_bounds(entity);
                        usable.has_visual_bounds = true;
                    }

                    ++pickup_index;
                } else
                {
                    const std::size_t target_index =
                        descriptors.doors.empty() ? 0 : std::min(use_index, descriptors.doors.size() - 1);
                    usable.label = descriptor_property_or(
                        entity,
                        "label",
                        descriptor_property_or(
                            entity,
                            "message",
                            kind == DescriptorEntityKind::Panel ? "Использовать панель" : "Использовать"
                        )
                    );
                    usable.target = descriptor_property_or(
                        entity,
                        "target",
                        descriptors.doors.empty() ? std::string{} : descriptors.doors[target_index].name
                    );
                    usable.required_item = descriptor_property_or(
                        entity,
                        "required_item",
                        descriptor_property_or(entity, "requires", std::string{})
                    );
                    usable.required_item_name = descriptor_property_or(
                        entity,
                        "required_item_name",
                        descriptor_property_or(entity, "required_item_label", usable.required_item)
                    );
                    std::istringstream targets{descriptor_property_or(entity, "required_targets", std::string{})};
                    for (std::string target; targets >> target;)
                        usable.required_targets.push_back(std::move(target));
                    usable.chain_target = descriptor_property_or(
                        entity,
                        "chain_target",
                        descriptor_property_or(entity, "on_activate_target", std::string{})
                    );
                    usable.locked_message = descriptor_property_or(
                        entity,
                        "locked_message",
                        descriptor_property_or(entity, "locked_text", std::string{})
                    );
                    usable.success_message = descriptor_property_or(
                        entity,
                        "success_message",
                        descriptor_property_or(entity, "success_text", std::string{})
                    );
                    usable.denied_message = descriptor_property_or(
                        entity,
                        "denied_message",
                        descriptor_property_or(entity, "denied_text", std::string{})
                    );
                    usable.track_target_door = descriptor_parse_bool_property(
                        entity,
                        "track_target_door",
                        usable.visual_kind == UsableVisualKind::Panel ? false : true
                    );

                    if (usable.visual_kind == UsableVisualKind::Panel)
                    {
                        usable.visual_bounds = parse_panel_bounds(entity, usable.panel_mount_axis);
                        usable.has_visual_bounds = true;
                    }

                    ++use_index;
                }

                descriptors.usables.push_back(std::move(usable));
                continue;
            }

            TriggerDesc trigger{};
            trigger.authored_entity_index = static_cast<int>(entity_index);
            const std::size_t target_index =
                descriptors.doors.empty() ? 0 : std::min(trigger_index, descriptors.doors.size() - 1);
            trigger.name = descriptor_property_or(entity, "targetname", "trigger_" + std::to_string(trigger_index));
            trigger.target = descriptor_property_or(
                entity,
                "target",
                descriptors.doors.empty() ? std::string{} : descriptors.doors[target_index].name
            );
            trigger.action_kind = parse_trigger_action_kind(entity);

            glm::vec3 size{
                descriptor_parse_float_property(entity, "width").value_or(1.5F),
                descriptor_parse_float_property(entity, "height").value_or(2.0F),
                descriptor_parse_float_property(entity, "depth").value_or(1.5F),
            };
            if (const auto compact_size = descriptor_parse_vec3_property(entity, "size"); compact_size.has_value())
            {
                size = *compact_size;
            }

            const float width = std::max(size.x, 0.1F);
            const float height = std::max(size.y, 0.1F);
            const float depth = std::max(size.z, 0.1F);
            trigger.bounds = make_centered_aabb(
                entity.origin + glm::vec3{0.0F, height * 0.5F, 0.0F},
                glm::vec3{width * 0.5F, height * 0.5F, depth * 0.5F}
            );
            trigger.once = descriptor_parse_bool_property(entity, "once", true);
            descriptors.triggers.push_back(std::move(trigger));
            ++trigger_index;
        }

        for (const DoorDesc& door : descriptors.doors)
        {
            const bool has_explicit_usable =
                std::ranges::any_of(descriptors.usables, [&door](const UsableDesc& usable) {
                    return usable.target == door.name;
                });
            if (has_explicit_usable || !door.automatic_use)
            {
                continue;
            }

            UsableDesc usable{};
            usable.generated_from_entity_index = door.authored_entity_index;
            usable.label = "Использовать";
            usable.target = door.name;
            usable.origin = descriptor_bounds_center(door.closed_bounds);
            usable.origin.y = std::clamp(usable.origin.y, door.closed_bounds.mins.y + 1.0F, door.closed_bounds.maxs.y);
            usable.use_radius = std::max(descriptor_bounds_width(door), 2.0F);
            usable.track_target_door = true;
            descriptors.usables.push_back(std::move(usable));
        }

        return descriptors;
    }
} // namespace RelayCore::gameplay
