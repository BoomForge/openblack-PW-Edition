// Shared texture controls used by both asset viewers. GPL-3.0-or-later.
#pragma once
#include <entt/fwd.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
namespace openblack::debug::gui
{
class PWTexturePanel
{
public:
    void Draw(entt::id_type id);
    void Update();
private:
    enum class Action { Import, Reload, Restore, ExportOriginal, ExportCurrent, ReloadMaterial };
    struct DialogState;
    std::shared_ptr<DialogState> _dialog;
    std::optional<entt::id_type> _selected;
    std::optional<Action> _action;
    entt::id_type _target {};
    std::string _source, _queuedPath, _status;
    std::filesystem::path _exported;
    bool _original = false;
    void Browse(entt::id_type id);
};
}
