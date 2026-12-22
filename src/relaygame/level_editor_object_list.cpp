#include "relaygame/level_editor_object_list.h"

#include "relaygame/level_editor_document.h"

#include <SDL3/SDL_stdinc.h>
#include <imgui.h>
#include <string>
#include <string_view>

namespace RelayGame
{
    void draw_editor_object_links(LevelEditorDocument& document)
    {
        const auto selected = document.selection();
        if (!selected || !selected->entity)
            return;
        const auto& entities = document.level().entities;
        const auto& source = entities[selected->index];
        constexpr const char* fields[] = {"target", "chain_target", "required_target", "stop_target", "close_door"};
        const auto property = [](const RelayCore::EntitySpawnData& entity, const char* key) -> std::string_view {
            const auto it = entity.properties.find(key);
            return it == entity.properties.end() ? std::string_view{} : std::string_view{it->second};
        };
        const auto row = [&](std::size_t index, const char* field, const char* direction) {
            const auto name = property(entities[index], "targetname");
            std::string label = std::string(direction) + " #" + std::to_string(index + 1) + " ";
            label += name.empty() ? std::string_view{entities[index].classname} : name;
            label += std::string(" (") + field + ")";
            if (ImGui::Selectable(label.c_str()))
                document.select(EditorSelection{true, index});
        };

        // Outgoing rows navigate to the named destination, not back to the selected source.
        for (const char* field : fields)
        {
            const auto target = property(source, field);
            if (target.empty())
                continue;
            bool matched = false;
            for (std::size_t i = 0; i < entities.size(); ++i)
                if (property(entities[i], "targetname") == target)
                {
                    row(i, field, "→");
                    matched = true;
                }
            if (!matched)
            {
                ImGui::TextDisabled("→ %s (%s)", target.data(), field);
                ImGui::SetItemTooltip("Нет объекта с таким именем. Это может быть состоянием или событием.");
            }
        }

        // Incoming rows navigate to the object which refers to this one.
        const auto name = property(source, "targetname");
        if (name.empty())
            return;
        for (std::size_t i = 0; i < entities.size(); ++i)
        {
            if (i == selected->index)
                continue;
            for (const char* field : fields)
                if (property(entities[i], field) == name)
                    row(i, field, "←");
        }
    }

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
