#pragma once

namespace RelayGame
{
    class LevelEditorDocument;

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
