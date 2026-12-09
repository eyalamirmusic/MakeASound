#include "ParameterGroup.h"
#include "IdPath.h"
#include "../State/StateContext.h"
#include <eacp/Core/Utils/Strings.h>

#include <cmath>

namespace MakeASound
{
namespace
{
std::string join(const std::string& prefix, std::string_view name, char separator)
{
    auto joined = prefix;

    if (!joined.empty() && !name.empty())
        joined += separator;

    joined += name;
    return joined;
}

std::string joinId(const std::string& prefix, std::string_view id)
{
    auto joined = prefix;
    appendIdSegment(joined, id);
    return joined;
}

Miro::Options slotOptions(const Miro::Reflector& ref, Miro::Shape shape)
{
    auto options = ref.options();
    options.shape = shape;
    options.nullable = false;
    options.omittable = false;
    return options;
}

void saveParameter(Miro::Reflector& ref, const Parameter& param)
{
    switch (param.stateFormat())
    {
        case Parameter::StateFormat::Text:
        {
            auto text = param.toStateText();
            ref.visit(text);
            return;
        }

        case Parameter::StateFormat::Bool:
        {
            auto on = param.getValue() >= 0.5f;
            ref.visit(on);
            return;
        }

        case Parameter::StateFormat::Number:
            break;
    }

    auto number = eacp::Strings::tryParse<double>(param.toStateText())
                      .value_or(param.getValue());
    ref.visit(number);
}

bool loadParameter(Miro::Reflector& ref, Parameter& param)
{
    switch (ref.kind())
    {
        case Miro::ValueKind::String:
        {
            auto text = std::string {};
            ref.visit(text);
            return param.fromStateText(text);
        }

        case Miro::ValueKind::Number:
        {
            auto number = 0.0;
            ref.visit(number);

            if (!std::isfinite(number))
                return false;

            param.setValue(static_cast<float>(number));
            return true;
        }

        case Miro::ValueKind::Bool:
        {
            auto on = false;
            ref.visit(on);
            param.setValue(on ? 1.f : 0.f);
            return true;
        }

        default:
            return false;
    }
}
} // namespace

ParameterGroup::ParameterGroup(std::string_view nameToUse, GroupOptions options)
    : groupName(nameToUse)
    , groupId(options.id.empty() ? nameToUse : options.id)
    , automatable(options.automatable)
    , persistent(options.persistent)
    , moveReports(options.reportsPluginMoves)
{
}

void ParameterGroup::addParameter(Parameter& param)
{
    assert(!hasKey(param.id()) && "two members of a group share an id");
    entries.add(Entry {&param, nullptr});
}

void ParameterGroup::addGroup(ParameterGroup& group)
{
    assert(&group != this && "a group cannot hold itself");
    assert((group.id().empty() || !hasKey(group.id()))
           && "two members of a group share an id");
    entries.add(Entry {nullptr, &group});
}

void ParameterGroup::addChild(std::string_view nameToUse,
                              ParameterGroup& group,
                              GroupOptions options)
{
    group.groupName = nameToUse;
    group.groupId = options.id.empty() ? nameToUse : options.id;
    group.automatable = group.automatable && options.automatable;
    group.persistent = group.persistent && options.persistent;

    if (options.reportsPluginMoves)
        group.moveReports = options.reportsPluginMoves;

    addGroup(group);
}

bool ParameterGroup::hasKey(std::string_view key) const
{
    for (const auto& entry: entries)
    {
        if (entry.param != nullptr)
        {
            if (entry.param->id() == key)
                return true;
        }
        else if (entry.group->id().empty() ? entry.group->hasKey(key)
                                           : entry.group->id() == key)
        {
            return true;
        }
    }

    return false;
}

void ParameterGroup::forEach(const Visitor& visitor) const
{
    forEachMember(
        [&visitor](const Member& member)
        {
            visitor(member.param,
                    member.id,
                    member.displayName,
                    member.automatable,
                    member.persistent,
                    member.groups);
        });
}

void ParameterGroup::forEachMember(const MemberVisitor& visitor) const
{
    auto enclosing = Vector<const ParameterGroup*> {};
    walk(visitor, {}, {}, true, true, {}, enclosing);
}

void ParameterGroup::walk(const MemberVisitor& visitor,
                          const std::string& idPrefix,
                          const std::string& displayPrefix,
                          bool inheritedAutomatable,
                          bool inheritedPersistent,
                          std::optional<bool> inheritedMoveReports,
                          Vector<const ParameterGroup*>& enclosing) const
{
    auto groupAutomatable = inheritedAutomatable && automatable;
    auto groupPersistent = inheritedPersistent && persistent;
    auto groupMoveReports = moveReports ? moveReports : inheritedMoveReports;

    for (const auto& entry: entries)
    {
        if (entry.param != nullptr)
        {
            auto& param = *entry.param;
            auto id = joinId(idPrefix, param.id());
            auto displayName = join(displayPrefix, param.name(), ' ');
            auto ownMoveReports = param.reportsPluginMoves();

            visitor({param,
                     id,
                     displayName,
                     groupAutomatable && param.isAutomatable(),
                     groupPersistent && param.isPersistent(),
                     ownMoveReports ? ownMoveReports : groupMoveReports,
                     std::span<const ParameterGroup* const>(enclosing.data(),
                                                            enclosing.size())});
            continue;
        }

        // A nameless group adds no segment, so it is no group to a host either.
        auto& group = *entry.group;
        auto named = !group.id().empty();

        if (named)
            enclosing.add(&group);

        group.walk(visitor,
                   joinId(idPrefix, group.id()),
                   join(displayPrefix, group.name(), ' '),
                   groupAutomatable,
                   groupPersistent,
                   groupMoveReports,
                   enclosing);

        if (named)
            enclosing.pop_back();
    }
}

void ParameterGroup::reflect(Miro::Reflector& ref)
{
    // A load handed no object says nothing, so it moves nothing.
    if (!persistent || (ref.isLoading() && ref.kind() != Miro::ValueKind::Object))
        return;

    reflectEntries(ref, isSession(ref));
}

void ParameterGroup::reflectEntries(Miro::Reflector& ref, bool session)
{
    for (const auto& entry: entries)
    {
        if (entry.param != nullptr)
        {
            auto& param = *entry.param;

            if (!param.isPersistent() || (param.isSessionOnly() && !session))
                continue;

            auto& slot =
                ref.atKey(param.id(), slotOptions(ref, Miro::Shape::Primitive));

            if (ref.isSaving())
                saveParameter(slot, param);
            else if (!loadParameter(slot, param))
                param.resetToDefault();

            continue;
        }

        auto& group = *entry.group;

        if (!group.persistent)
            continue;

        if (group.id().empty())
        {
            group.reflectEntries(ref, session);
            continue;
        }

        auto& slot = ref.atKey(group.id(), slotOptions(ref, Miro::Shape::Object));

        if (ref.isLoading() && slot.kind() != Miro::ValueKind::Object)
            group.resetToDefaults(session);
        else
            group.reflectEntries(slot, session);
    }
}

void ParameterGroup::resetToDefaults(bool session) noexcept
{
    for (const auto& entry: entries)
    {
        if (entry.group != nullptr)
        {
            if (entry.group->persistent)
                entry.group->resetToDefaults(session);
        }
        else if (entry.param->isPersistent()
                 && (session || !entry.param->isSessionOnly()))
        {
            entry.param->resetToDefault();
        }
    }
}

} // namespace MakeASound
