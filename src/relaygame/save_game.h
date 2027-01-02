#pragma once

#include "relaygame/enemy_runtime.h"
#include "relaygame/player_controller.h"
#include "relaygame/player_feedback.h"
#include "relaygame/runtime_model.h"
#include "relaygame/glass_damage.h"

#include <filesystem>
#include <optional>
#include <string>

namespace RelayGame
{
    struct LevelSession;

    inline constexpr std::int64_t saved_game_format_version = 5;
    struct SavedGame {
        RelayGame::RuntimeLevelSnapshot world;
        GroundedPlayerController::State player;
        std::uint64_t level_fingerprint = 0;
        float played_seconds = 0;
        bool flashlight = false;
        // One flat snapshot per inactive map; nested histories are rejected by the file format.
        std::vector<SavedGame> visited_levels;
        std::vector<EnemyState> enemies;
        // Named arrival retained for respawning; old saves use the level's default spawn.
        std::string level_entry;
        // Optional version-5 presentation state, also kept in each visited map.
        std::vector<InstructionEntry> instructions;
        std::vector<GlassPaneSave> glass_panes;
        std::vector<BulletImpactMark> glass_marks;
    };

    [[nodiscard]] auto fingerprint_level(const RelayCore::BlockoutLevel& level) -> std::uint64_t;
    enum class LevelMatch {
        Incompatible,
        Compatible,
        CampaignLayout
    };
    [[nodiscard]] auto match_saved_level(const RelayCore::BlockoutLevel& level, std::uint64_t expected) -> LevelMatch;
    [[nodiscard]] auto repaired_portal_position(
        const RelayCore::BlockoutLevel& level, glm::vec3 position, std::uint64_t saved_fingerprint = 0
    )
        -> std::optional<glm::vec3>;
    [[nodiscard]] inline auto matches_level_fingerprint(const RelayCore::BlockoutLevel& level, std::uint64_t expected)
        -> bool
    {
        return match_saved_level(level, expected) != LevelMatch::Incompatible;
    }
    [[nodiscard]] auto remap_lab_airlock(
        const RelayCore::BlockoutLevel& level,
        const RuntimeObjectRegistry& registry,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const SavedGame& save
    ) -> std::optional<RuntimeLevelSnapshot>;
    [[nodiscard]] auto remap_intake_layout(
        const RelayCore::BlockoutLevel& level,
        const RuntimeObjectRegistry& registry,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const SavedGame& save
    ) -> std::optional<SavedGame>;
    [[nodiscard]] auto remap_pump_priming(
        const RelayCore::BlockoutLevel& level,
        const RuntimeObjectRegistry& registry,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const SavedGame& save
    ) -> std::optional<RuntimeLevelSnapshot>;
    [[nodiscard]] auto remap_settling_hydraulic(
        const RelayCore::BlockoutLevel& level,
        const RuntimeObjectRegistry& registry,
        std::span<const RelayCore::gameplay::RuntimeDoor> doors,
        std::span<const RelayCore::gameplay::RuntimeUsable> usables,
        const SavedGame& save
    ) -> std::optional<RuntimeLevelSnapshot>;
    // In-memory bridge for one stock map update; the caller still performs normal snapshot validation.
    [[nodiscard]] auto remap_pre_g023_containment_save(const LevelSession& session, const SavedGame& save)
        -> std::optional<SavedGame>;
    [[nodiscard]] auto load_saved_game(const std::filesystem::path& path) -> SavedGame;
    void write_saved_game(const std::filesystem::path& path, const SavedGame& save);
} // namespace RelayGame
