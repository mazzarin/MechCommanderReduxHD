#include "stdafx.h"
#include "iface/MCBattleModel.h"
#include "object/MCGameObject.h"

auto MCSalvageList::Add(std::shared_ptr<MCGameObject> obj) -> bool
{
    if (Contains(*obj))
    {
        return false;
    }

    _Objects.push_back(obj);
    return true;
}

auto MCSalvageList::Remove(const MCGameObject& obj) -> bool
{
    const auto found = std::ranges::find_if(_Objects, [&obj](const std::weak_ptr<MCGameObject>& listed)
                                            { return listed.lock().get() == &obj; });

    if (found == _Objects.end())
    {
        return false;
    }

    _Objects.erase(found);
    return true;
}

auto MCSalvageList::RemoveIf(const std::function<bool(const std::shared_ptr<MCGameObject>&)>& drop) -> void
{
    std::erase_if(_Objects, [&drop](const std::weak_ptr<MCGameObject>& listed) { return drop(LockObject(listed)); });
}

auto MCSalvageList::operator[](size_t index) const -> std::shared_ptr<MCGameObject>
{
    return LockObject(_Objects[index]);
}

auto MCSalvageList::Pins() const -> std::vector<std::shared_ptr<MCGameObject>>
{
    std::vector<std::shared_ptr<MCGameObject>> pins;
    pins.reserve(_Objects.size());

    for (const std::weak_ptr<MCGameObject>& listed : _Objects)
    {
        pins.push_back(LockObject(listed));
    }

    return pins;
}

auto MCSalvageList::Contains(const MCGameObject& obj) const -> bool
{
    return std::ranges::any_of(_Objects, [&obj](const std::weak_ptr<MCGameObject>& listed)
                               { return listed.lock().get() == &obj; });
}

auto MCBattleModel::Clear() -> void
{
    Salvage.Clear();
}
