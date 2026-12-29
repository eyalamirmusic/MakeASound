#pragma once

// Internal to the hosted formats.

#include "../Plugin/Parameters/ParameterGroup.h"

#include <algorithm>
#include <functional>
#include <type_traits>

namespace MakeASound::Hosting
{

// A hosted plugin's parameters, owned in the plugin's order, and a view of them
// sorted by the format's id (`idOf`), so the audio thread finds one with a
// binary search. Filled with add() and then build(), once, when loaded.
template <typename Param, auto idOf>
class HostedParameterIndex
{
public:
    using Id =
        std::remove_cvref_t<std::invoke_result_t<decltype(idOf), const Param&>>;

    void add(OwningPointer<Param> param) { storage.add(std::move(param)); }

    // After the last add(): the group to build the ParameterList over.
    ParameterGroup& build()
    {
        group.addAll(storage);

        for (auto& param: storage)
            byId.add(param.get());

        std::sort(byId.begin(),
                  byId.end(),
                  [](const Param* a, const Param* b)
                  { return std::invoke(idOf, *a) < std::invoke(idOf, *b); });

        return group;
    }

    Param* find(Id id) const noexcept
    {
        auto before = [](const Param* param, Id target)
        { return std::invoke(idOf, *param) < target; };
        auto found = std::lower_bound(byId.begin(), byId.end(), id, before);

        if (found == byId.end() || std::invoke(idOf, **found) != id)
            return nullptr;

        return *found;
    }

    int size() const noexcept { return storage.size(); }
    bool empty() const noexcept { return storage.empty(); }
    bool contains(int index) const noexcept { return index >= 0 && index < size(); }

    Param& operator[](int index) const noexcept { return *storage[index]; }

    auto begin() const noexcept { return storage.begin(); }
    auto end() const noexcept { return storage.end(); }

    const Vector<Param*>& sortedById() const noexcept { return byId; }

private:
    struct Group : ParameterGroup
    {
        void addAll(Vector<OwningPointer<Param>>& params) { add(params); }
    };

    Vector<OwningPointer<Param>> storage;
    Group group;
    Vector<Param*> byId;
};

} // namespace MakeASound::Hosting
