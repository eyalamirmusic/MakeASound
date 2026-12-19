#pragma once

#include "../Common/Common.h"

#include <string>

namespace MakeASound
{

// Port ids that survive a rescan: one slot per stable platform identity.
class MidiPortRegistry
{
public:
    // Before a pass of idFor().
    void beginScan();

    // A second port with the same identity in one scan gets a slot of its own.
    int idFor(const std::string& identity, int portNumber);

    // Where that id sat in the last scan, or -1 once it is gone.
    int portNumberForId(int id) const;

    void clear();

private:
    struct Entry
    {
        std::string identity;
        int portNumber {-1};
        bool claimed {false};
    };

    Vector<Entry> entries;
};

} // namespace MakeASound
