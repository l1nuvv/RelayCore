#pragma once

namespace RelayGame
{
    class LevelEditorDocument;

    void draw_editor_object_links(LevelEditorDocument& document);

    class LevelEditorObjectList {
    public:
        void draw(LevelEditorDocument& document);
        void clear_search()
        {
            query_[0] = '\0';
        }

    private:
        char query_[128]{};
    };
} // namespace RelayGame
