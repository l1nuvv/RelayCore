#include "relaycore/core/paths.h"
#include "relaycore/world/blockout_loader.h"
#include "relaygame/level_editor_document.h"
#include "relaygame/level_editor_object_list.h"
#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <imgui.h>
#include <memory>

TEST_CASE("editor object search selects the authored Power Restoration model without changing the map")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    RelayGame::LevelEditorDocument document;
    document.reset(RelayCore::load_blockout_level(RelayCore::core::asset_path("levels/power_restoration.toml")));
    const auto revision = document.revision();
    const auto& entities = document.level().entities;
    const auto pump = std::ranges::find_if(entities, [](const auto& entity) {
        const auto model = entity.properties.find("model");
        return model != entity.properties.end() && model->second == "models/power_pump.rcmodel";
    });
    REQUIRE(pump != entities.end());
    const RelayGame::EditorSelection pump_row{true, static_cast<std::size_t>(pump - entities.begin())};

    const std::unique_ptr<ImGuiContext, decltype(&ImGui::DestroyContext)> context{
        ImGui::CreateContext(), ImGui::DestroyContext
    };
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {450, 320};
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    RelayGame::LevelEditorObjectList list;
    ImVec2 search, first_row;
    const auto frame = [&] {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Object list", nullptr, ImGuiWindowFlags_NoTitleBar);
        const auto start = ImGui::GetCursorScreenPos();
        search = {start.x + 20, start.y + ImGui::GetFrameHeight() * .5F};
        first_row = {search.x, start.y + ImGui::GetFrameHeightWithSpacing() + ImGui::GetTextLineHeight() * .75F};
        list.draw(document);
        ImGui::End();
        ImGui::Render();
    };
    const auto click = [&](ImVec2 position) {
        io.AddMousePosEvent(position.x, position.y);
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
    };
    frame();
    click(search);
    io.AddInputCharactersUTF8("POWER_PUMP");
    frame();
    CHECK_FALSE(document.selection());
    click(first_row);
    REQUIRE(document.selection() == pump_row);

    click(search);
    io.AddInputCharactersUTF8("_no_match");
    frame();
    click(first_row);
    CHECK(document.selection() == pump_row);
    click(search);
    io.AddKeyEvent(ImGuiKey_Escape, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Escape, false);
    frame();
    click(first_row);
    std::size_t first = 0;
    while (first < entities.size() && !document.visible_entity(first))
        ++first;
    CHECK(document.selection() == (RelayGame::EditorSelection{true, first}));
    const auto choose = [&](const char* query) -> const RelayCore::EntitySpawnData& {
        list.clear_search();
        frame();
        click(search);
        io.AddInputCharactersUTF8(query);
        frame();
        click(first_row);
        REQUIRE(document.selection());
        return entities.at(document.selection()->index);
    };
    CHECK(choose("ПРОМЫТЬ").properties.at("title") == "Промыть фильтр");
    CHECK(choose("bus_relay").properties.at("targetname") == "bus_relay");
    CHECK(choose("terminal").properties.at("kind") == "terminal");
    CHECK(choose("level_exit").classname == "level_exit");
    CHECK_FALSE(document.dirty());
    CHECK(document.revision() == revision);
}
