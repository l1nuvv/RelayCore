#include "relaygame/level_editor_object_list.h"

#include "relaygame/level_editor_document.h"

#include <SDL3/SDL_stdinc.h>
#include <imgui.h>
#include <string>
#include <string_view>

namespace RelayGame
{
    void LevelEditorObjectList::draw(LevelEditorDocument& document)
    {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint(
            "##object_search", "Имя, модель или тип", query_, sizeof(query_), ImGuiInputTextFlags_EscapeClearsAll
        );
        if (!ImGui::BeginListBox("##object_results", {-1, ImGui::GetTextLineHeightWithSpacing() * 7}))
            return;
        bool found = false;
        const auto& entities = document.level().entities;
        for (std::size_t i = 0; i < entities.size(); ++i)
        {
            if (!document.visible_entity(i))
                continue;
            const auto& entity = entities[i];
            const auto property = [&](const char* key) -> const char* {
                const auto it = entity.properties.find(key);
                return it == entity.properties.end() ? "" : it->second.c_str();
            };
            const char* name = property("targetname");
            const char* model = property("model");
            const char* kind = property("kind");
            const char* title = property("title");
            std::string label = "#" + std::to_string(i + 1) + "  ";
            if (*name)
                label += name;
            else if (*model)
            {
                const std::string_view path = model;
                label += path.substr(path.find_last_of("/\\") + 1);
            } else if (*title)
                label += title;
            else if (*kind)
                label += kind;
            else
                label += entity.classname == "player_spawn"   ? "Старт игрока"
                         : entity.classname == "render_light" ? "Свет"
                                                              : entity.classname;

            if (*query_ && !SDL_strcasestr(label.c_str(), query_) && !SDL_strcasestr(entity.classname.c_str(), query_)
                && !SDL_strcasestr(model, query_) && !SDL_strcasestr(kind, query_))
                continue;
            found = true;
            ImGui::PushID(static_cast<int>(i));
            const EditorSelection selection{true, i};
            if (ImGui::Selectable(label.c_str(), document.selection() == selection))
                document.select(selection);
            ImGui::SetItemTooltip(
                "%s  (%.2f, %.2f, %.2f)", entity.classname.c_str(), entity.origin.x, entity.origin.y, entity.origin.z
            );
            ImGui::PopID();
        }
        if (!found)
            ImGui::TextDisabled("Нет совпадений");
        ImGui::EndListBox();
    }
} // namespace RelayGame
