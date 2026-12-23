#pragma once

#include <array>
#include <string_view>

// What each planning page's step changed, sounded and said, as game: "buys, sales, repairs, refits and the drop come out
// as recorded whichever look does each" (ClassicTests.cpp) checks it. Recorded from 0.9.4, before the two looks' rules
// were made one; a step whose text has changed since changed on purpose. Written afresh with that test's --looks-log.
namespace MCLooksLog
{
    struct MCStep
    {
        std::string_view Chapter;
        std::string_view Name;
        std::string_view Modern;
        /// <summary>CLASSIC's, or <see cref="SameAsModern"/>.</summary>
        std::string_view Classic;
    };

    inline constexpr std::string_view SameAsModern = "=";

    // clang-format off
    inline constexpr auto Steps = std::to_array<MCStep>({
        {"PURCHASING", "a 'Mech bought",
         R"(points: 1985850
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 0: Commando A list 0 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
store PM100100: x4
save: #0546d21b
sounds 0x35
sounds 0x34
sounds 0xf
)",
         SameAsModern},
        {"PURCHASING", "two more bought, right button, arrow and Enter",
         R"(points: 1957550
spare 1: Commando A list 1 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
spare 2: Commando A list 2 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
store PM100100: x2
save: #7cbf7a07
sounds 0x34
sounds 0xf
)",
         R"(points: 1957550
spare 1: Commando A list 1 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
spare 2: Commando A list 2 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
store PM100100: x2
save: #7cbf7a07
sounds 0x35
sounds 0x34
sounds 0xf
)"},
        {"PURCHASING", "a buy's count past its most and under one, then cancelled",
         R"(sounds 0x35
sounds 0x34
sounds 0xf
sounds 0x33
sounds 0x33
sounds 0x33
sounds 0x33
sounds 0xf
sounds 0x33
sounds 0x33
sounds 0x33
sounds 0x33
sounds 0xf
)",
         R"(sounds 0x35
sounds 0x34
sounds 0xf
sounds 0x33
sounds 0x33
sounds 0x33
sounds 0x33
sounds 0xf
sounds 0xf
sounds 0x33
sounds 0x33
sounds 0x33
sounds 0xf
)"},
        {"PURCHASING", "a buy left with Escape",
         R"(sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"PURCHASING", "a store 'Mech let go back on the store",
         R"(sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"PURCHASING", "a store 'Mech let go nowhere",
         R"(sounds 0x35
sounds 0x33
)",
         SameAsModern},
        {"PURCHASING", "Escape with a store 'Mech in hand",
         R"(sounds 0x35
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"PURCHASING", "a 'Mech sold",
         R"(points: 1962775
spare part Laser: x1 list 1 row 4
spare part SR Missile Pack: x4 list 0 row 2
spare part Sensor - Basic: x1 list 2 row 41
save: #312675e8
spare 2: gone
sounds 0x35
sounds 0x34
sounds 0xf
)",
         SameAsModern},
        {"PURCHASING", "a 'Mech sold, right button and Enter",
         R"(points: 1968000
spare part Laser: x2 list 1 row 4
spare part SR Missile Pack: x8 list 0 row 2
spare part Sensor - Basic: x2 list 2 row 41
save: #deef129f
spare 1: gone
sounds 0x34
)",
         R"(points: 1968000
spare part Laser: x2 list 1 row 4
spare part SR Missile Pack: x8 list 0 row 2
spare part Sensor - Basic: x2 list 2 row 41
save: #deef129f
spare 1: gone
sounds 0x35
sounds 0x34
)"},
        {"PURCHASING", "a sale cancelled",
         R"(sounds 0x35
sounds 0x34
sounds 0xf
)",
         SameAsModern},
        {"PURCHASING", "a spare 'Mech let go back in INVENTORY",
         R"(sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"PURCHASING", "a spare 'Mech let go nowhere",
         R"(sounds 0x35
sounds 0x33
)",
         SameAsModern},
        {"PURCHASING", "Escape with a spare 'Mech in hand",
         R"(sounds 0x35
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"PURCHASING", "the mission's own 'Mech not sold",
         R"(sounds 0x35
sounds 0x33
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"PURCHASING", "a vehicle bought",
         R"(points: 1966500
spare vehicle 0: Swiftwind list 0 slot 0
store pv20000: x4
save: #1eed465b
sounds 0x35
sounds 0x34
sounds 0xf
)",
         SameAsModern},
        {"PURCHASING", "the vehicle sold",
         R"(points: 1967250
save: #86907490
spare vehicle 0: gone
sounds 0x35
sounds 0x34
sounds 0xf
)",
         SameAsModern},
        {"PURCHASING", "three of a part bought",
         R"(points: 1963860
spare part Pulse Laser: x3 list 0 row 0
spare part Laser: x2 list 2 row 4
spare part SR Missile Pack: x8 list 1 row 2
spare part Sensor - Basic: x2 list 3 row 41
store part Pulse Laser: x2 list 0 row 0
save: #9385a6dd
sounds 0x35
sounds 0x34
sounds 0xf
sounds 0xf
sounds 0xf
)",
         SameAsModern},
        {"PURCHASING", "two of the part sold",
         R"(points: 1964990
spare part Pulse Laser: x1 list 0 row 0
save: #dcd26a25
sounds 0x35
sounds 0x34
sounds 0xf
sounds 0xf
)",
         SameAsModern},
        {"PURCHASING", "Escape with a spare part in hand",
         R"(sounds 0x35
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"PURCHASING", "the last of the part sold",
         R"(points: 1965555
spare part Laser: x2 list 1 row 4
spare part SR Missile Pack: x8 list 0 row 2
spare part Sensor - Basic: x2 list 2 row 41
save: #e46e9518
spare part Pulse Laser: gone
sounds 0x35
sounds 0x34
sounds 0xf
)",
         SameAsModern},
        {"PURCHASING", "a MechWarrior hired",
         R"(points: 1962355
spare MechWarrior 0: BARON list 0
store pmw00060: status 1
save: #db3cc5c2
sounds 0x35
sounds 0x34
sounds 0xf
sounds MechWarrior 2
)",
         R"(points: 1962355
spare MechWarrior 0: BARON list 0
store pmw00060: status 1
save: #db3cc5c2
sounds MechWarrior 10
sounds 0xf
sounds MechWarrior 2
)"},
        {"PURCHASING", "Escape with a spare MechWarrior in hand",
         R"(sounds 0x35
)",
         R"(sounds MechWarrior 10
sounds 0x34
)"},
        {"PURCHASING", "a MechWarrior let go nowhere",
         R"(sounds 0x35
sounds 0x33
)",
         R"(sounds MechWarrior 10
sounds 0x33
)"},
        {"PURCHASING", "the MechWarrior dismissed",
         R"(points: 1963955
store pmw00060: status 3
save: #088ecb37
spare MechWarrior 0: gone
sounds 0x35
sounds 0x34
sounds 0xf
sounds MechWarrior 2
)",
         R"(points: 1963955
store pmw00060: status 3
save: #088ecb37
spare MechWarrior 0: gone
sounds MechWarrior 10
sounds 0x34
sounds 0xf
sounds MechWarrior 2
)"},
        {"PURCHASING", "no points for a 'Mech",
         R"(sounds 0x35
sounds 0x33
says "You do not have enough resource points to purchase this item."
)",
         SameAsModern},
        {"PURCHASING", "no points for a vehicle",
         R"(sounds 0x35
sounds 0x33
says "You do not have enough resource points to purchase this item."
)",
         SameAsModern},
        {"PURCHASING", "no points for a part",
         R"(sounds 0x35
sounds 0x33
says "You do not have enough resource points to purchase this item."
)",
         SameAsModern},
        {"PURCHASING", "no points for a MechWarrior",
         R"(sounds 0x35
sounds 0x33
says "You do not have enough resource points to purchase this item."
)",
         R"(sounds MechWarrior 10
sounds 0x33
says "You do not have enough resource points to purchase this item."
)"},
        {"PURCHASING", "a 'Mech none are left of",
         R"(sounds 0x35
sounds 0x33
says "Commando A wasn't bought: none left."
)",
         R"(sounds 0x33
)"},
        {"PURCHASING", "a vehicle none are left of",
         R"(sounds 0x35
sounds 0x33
says "Swiftwind wasn't bought: none left."
)",
         R"(sounds 0x33
)"},
        {"PURCHASING", "a part none are left of",
         R"(sounds 0x35
sounds 0x33
says "Pulse Laser wasn't bought: none left."
)",
         R"(sounds 0x33
)"},
        {"PURCHASING", "a 'Mech none are left of, and no points",
         R"(sounds 0x35
sounds 0x33
says "Commando A wasn't bought: none left."
)",
         R"(sounds 0x33
)"},
        {"PURCHASING", "a buy that takes the units to their limit",
         R"(points: 1985850
spare 46: Commando A list 46 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
store PM100100: x4
save: #712ee627
sounds 0x35
sounds 0x34
sounds 0xf
sounds 0x33
says "Inventory of 'Mechs and vehicles is at maximum.  Until you sell back units, you may not purchase new units and you will lose all future salvage."
)",
         SameAsModern},
        {"PURCHASING", "a 'Mech with no room for a unit",
         R"(sounds 0x35
sounds 0x33
says "Inventory of 'Mechs and vehicles is at maximum.  Until you sell back units, you may not purchase new units and you will lose all future salvage."
)",
         R"(sounds 0x33
says "Inventory of 'Mechs and vehicles is at maximum.  Until you sell back units, you may not purchase new units and you will lose all future salvage."
)"},
        {"PURCHASING", "a vehicle with no room for a unit",
         R"(sounds 0x35
sounds 0x33
says "Inventory of 'Mechs and vehicles is at maximum.  Until you sell back units, you may not purchase new units and you will lose all future salvage."
)",
         R"(sounds 0x33
says "Inventory of 'Mechs and vehicles is at maximum.  Until you sell back units, you may not purchase new units and you will lose all future salvage."
)"},
        {"PURCHASING", "a 'Mech with no room and no points",
         R"(sounds 0x35
sounds 0x33
says "Inventory of 'Mechs and vehicles is at maximum.  Until you sell back units, you may not purchase new units and you will lose all future salvage."
)",
         R"(sounds 0x33
says "Inventory of 'Mechs and vehicles is at maximum.  Until you sell back units, you may not purchase new units and you will lose all future salvage."
)"},
        {"the 'MECH BAY's force", "the second 'Mech worked on",
         R"(worked on: force 1
sounds 0x34
)",
         R"(worked on: force 1
)"},
        {"the 'MECH BAY's force", "the first 'Mech worked on",
         R"(worked on: force 0
sounds 0x34
)",
         R"(worked on: force 0
)"},
        {"the 'MECH BAY's force", "a 'Mech into the force",
         R"(force 0: Commando A list 0 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
force 1: Commando A list 1 slot 1 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 2: Commando W list 2 slot 2 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 3: Firestarter W list 3 slot 3 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
save: #91a4a863
spare 0: gone
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"the 'MECH BAY's force", "the 'Mech out of it",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 0: Commando A list 0 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
save: #5d469dab
force 3: gone
worked on: spare 0
sounds 0x35
sounds 0x34
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 0: Commando A list 0 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
save: #5d469dab
force 3: gone
worked on: -
sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's force", "a 'Mech into the force, right button",
         R"(force 0: Commando A list 0 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
force 1: Commando A list 1 slot 1 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 2: Commando W list 2 slot 2 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 3: Firestarter W list 3 slot 3 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
save: #91a4a863
spare 0: gone
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"the 'MECH BAY's force", "the 'Mech out of it, right button",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 0: Commando A list 0 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
save: #5d469dab
force 3: gone
worked on: spare 0
sounds 0x34
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 0: Commando A list 0 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
save: #5d469dab
force 3: gone
worked on: -
sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's force", "a spare 'Mech let go nowhere",
         R"(sounds 0x35
sounds 0x33
)",
         SameAsModern},
        {"the 'MECH BAY's force", "Escape with a spare 'Mech in hand",
         R"(sounds 0x35
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's force", "a force 'Mech let go nowhere",
         R"(sounds 0x35
sounds 0x33
)",
         SameAsModern},
        {"the 'MECH BAY's force", "Escape with a force 'Mech in hand",
         R"(sounds 0x35
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's force", "a vehicle into the force",
         R"(force vehicle 0: Swiftwind list 0 slot 3
save: #fe334f45
spare vehicle 0: gone
worked on: force vehicle 0
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"the 'MECH BAY's force", "the vehicle out of it",
         R"(spare vehicle 0: Swiftwind list 0 slot 3
save: #5d469dab
force vehicle 0: gone
worked on: spare vehicle 0
sounds 0x35
sounds 0x34
)",
         R"(spare vehicle 0: Swiftwind list 0 slot 3
save: #5d469dab
force vehicle 0: gone
worked on: -
sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's force", "a vehicle into the force, right button",
         R"(force vehicle 0: Swiftwind list 0 slot 3
save: #fe334f45
spare vehicle 0: gone
worked on: force vehicle 0
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"the 'MECH BAY's force", "the vehicle out of it, right button",
         R"(spare vehicle 0: Swiftwind list 0 slot 3
save: #5d469dab
force vehicle 0: gone
worked on: spare vehicle 0
sounds 0x34
)",
         R"(spare vehicle 0: Swiftwind list 0 slot 3
save: #5d469dab
force vehicle 0: gone
worked on: -
sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's force", "Escape with a spare vehicle in hand",
         R"(sounds 0x35
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's force", "a 'Mech into a full force",
         R"(sounds 0x35
sounds 0x33
says "The Ready Area only has room for 15 units."
)",
         SameAsModern},
        {"the 'MECH BAY's force", "a vehicle into a full force",
         R"(sounds 0x35
sounds 0x33
says "The Ready Area only has room for 15 units."
)",
         SameAsModern},
        {"the 'MECH BAY's force", "the 'Mech over the one worked on out",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 0: Commando A list 0 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
save: #5d469dab
force 3: gone
worked on: force 0
sounds 0x35
sounds 0x34
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 0: Commando A list 0 slot 0 MechWarrior -1=- armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
save: #5d469dab
force 3: gone
worked on: -
sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's force", "a 'Mech with its MechWarrior out of the force",
         R"(force 1: Firestarter W list 1 slot 1 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 1: Commando W list 1 slot 1 MechWarrior -1=- armour 103 #1ec6d94c engine 0 parts 6 #600be175
aboard 1: LYNX assigned
spare MechWarrior 1: HUNTER list 1
save: #d8845b14
force 2: gone
aboard 2: gone
worked on: spare 1
sounds 0x35
sounds 0x34
)",
         R"(force 1: Firestarter W list 1 slot 1 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 1: Commando W list 1 slot 1 MechWarrior -1=- armour 103 #1ec6d94c engine 0 parts 6 #600be175
aboard 1: LYNX assigned
spare MechWarrior 1: HUNTER list 1
save: #d8845b14
force 2: gone
aboard 2: gone
worked on: -
sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's force", "a 'Mech not worked on out of the force",
         R"(force 1: Firestarter W list 1 slot 1 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 1: Commando W list 1 slot 1 MechWarrior -1=- armour 103 #1ec6d94c engine 0 parts 6 #600be175
aboard 1: LYNX assigned
spare MechWarrior 1: HUNTER list 1
save: #d8845b14
force 2: gone
aboard 2: gone
sounds 0x35
sounds 0x34
)",
         R"(force 1: Firestarter W list 1 slot 1 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 1: Commando W list 1 slot 1 MechWarrior -1=- armour 103 #1ec6d94c engine 0 parts 6 #600be175
aboard 1: LYNX assigned
spare MechWarrior 1: HUNTER list 1
save: #d8845b14
force 2: gone
aboard 2: gone
worked on: -
sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's force", "a 'Mech not worked on, right button",
         R"(force 1: Firestarter W list 1 slot 1 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
spare 1: Commando W list 1 slot 1 MechWarrior -1=- armour 103 #1ec6d94c engine 0 parts 6 #600be175
aboard 1: LYNX assigned
spare MechWarrior 1: HUNTER list 1
save: #d8845b14
force 2: gone
aboard 2: gone
sounds 0x34
)",
         R"(worked on: force 1
)"},
        {"the 'MECH BAY's force", "a vehicle not worked on clicked",
         R"(worked on: force vehicle 0
sounds 0x34
)",
         R"(worked on: force vehicle 0
)"},
        {"the 'MECH BAY's force", "a vehicle not worked on out of the force",
         R"(spare vehicle 0: Swiftwind list 0 slot 3
save: #5d469dab
force vehicle 0: gone
sounds 0x35
sounds 0x34
)",
         R"(spare vehicle 0: Swiftwind list 0 slot 3
save: #5d469dab
force vehicle 0: gone
worked on: -
sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's MechWarriors", "a 'Mech's MechWarrior out",
         R"(force 0: Commando A list 0 slot 0 MechWarrior -1=- armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 0=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 0: HUNTER assigned
aboard 1: LYNX assigned
spare MechWarrior 1: BEAST list 1
save: #ee3587c4
aboard 2: gone
sounds 0x35
sounds MechWarrior 2
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior -1=- armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 0=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 0: HUNTER assigned
aboard 1: LYNX assigned
spare MechWarrior 1: BEAST list 1
save: #ee3587c4
aboard 2: gone
sounds MechWarrior 10
sounds MechWarrior 2
)"},
        {"the 'MECH BAY's MechWarriors", "a MechWarrior aboard the empty 'Mech",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BARON armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 0: BARON assigned
aboard 1: HUNTER assigned
aboard 2: LYNX assigned
spare MechWarrior 0: BEAST list 0
save: #9d866a28
spare MechWarrior 1: gone
sounds 0x35
sounds MechWarrior 2
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BARON armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 0: BARON assigned
aboard 1: HUNTER assigned
aboard 2: LYNX assigned
spare MechWarrior 0: BEAST list 0
save: #9d866a28
spare MechWarrior 1: gone
sounds MechWarrior 10
sounds MechWarrior 2
)"},
        {"the 'MECH BAY's MechWarriors", "a 'Mech's MechWarrior out, right button",
         R"(force 0: Commando A list 0 slot 0 MechWarrior -1=- armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 0=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 0: HUNTER assigned
aboard 1: LYNX assigned
spare MechWarrior 0: BARON list 0
spare MechWarrior 1: BEAST list 1
save: #ee3587c4
aboard 2: gone
sounds 0x35
sounds MechWarrior 2
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior -1=- armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 0=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 0: HUNTER assigned
aboard 1: LYNX assigned
spare MechWarrior 0: BARON list 0
spare MechWarrior 1: BEAST list 1
save: #ee3587c4
aboard 2: gone
sounds MechWarrior 10
sounds MechWarrior 2
)"},
        {"the 'MECH BAY's MechWarriors", "a MechWarrior aboard the 'Mech worked on, right button",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BARON armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 0: BARON assigned
aboard 1: HUNTER assigned
aboard 2: LYNX assigned
spare MechWarrior 0: BEAST list 0
save: #9d866a28
spare MechWarrior 1: gone
sounds 0x35
sounds MechWarrior 2
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BARON armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 2=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 0: BARON assigned
aboard 1: HUNTER assigned
aboard 2: LYNX assigned
spare MechWarrior 0: BEAST list 0
save: #9d866a28
spare MechWarrior 1: gone
sounds MechWarrior 10
sounds MechWarrior 2
)"},
        {"the 'MECH BAY's MechWarriors", "a 'Mech's MechWarrior let go nowhere",
         R"(sounds 0x35
sounds 0x33
)",
         R"(sounds MechWarrior 10
sounds 0x33
)"},
        {"the 'MECH BAY's MechWarriors", "Escape with a 'Mech's MechWarrior in hand",
         R"(sounds 0x35
)",
         R"(sounds MechWarrior 10
sounds 0x34
)"},
        {"the 'MECH BAY's MechWarriors", "a spare MechWarrior let go nowhere",
         R"(sounds 0x35
sounds 0x33
)",
         R"(sounds MechWarrior 10
sounds 0x33
)"},
        {"the 'MECH BAY's MechWarriors", "Escape with a spare MechWarrior in hand",
         R"(sounds 0x35
)",
         R"(sounds MechWarrior 10
sounds 0x34
)"},
        {"the 'MECH BAY's MechWarriors", "a MechWarrior aboard a 'Mech with one",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BARON armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
aboard 0: BARON assigned
spare MechWarrior 0: BEAST list 0
save: #9d866a28
sounds 0x35
sounds MechWarrior 2
)",
         R"()"},
        {"the 'MECH BAY's MechWarriors", "a 'Mech's MechWarrior let go on another 'Mech",
         R"(force 0: Commando A list 0 slot 0 MechWarrior -1=- armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
force 1: Commando W list 1 slot 1 MechWarrior 0=BEAST armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 1: LYNX assigned
spare MechWarrior 1: HUNTER list 1
save: #09b05a28
aboard 2: gone
sounds 0x35
sounds MechWarrior 2
)",
         R"(sounds MechWarrior 10
sounds 0x33
)"},
        {"the 'MECH BAY's MechWarriors", "the MechWarrior of a 'Mech not worked on out",
         R"(force 1: Commando W list 1 slot 1 MechWarrior -1=- armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 1: LYNX assigned
spare MechWarrior 1: HUNTER list 1
save: #139fe22a
aboard 2: gone
sounds 0x35
sounds MechWarrior 2
)",
         R"(force 1: Commando W list 1 slot 1 MechWarrior -1=- armour 103 #1ec6d94c engine 0 parts 6 #600be175
force 2: Firestarter W list 2 slot 2 MechWarrior 1=LYNX armour 131 #4ed2c316 engine 0 parts 5 #66706467
aboard 1: LYNX assigned
spare MechWarrior 1: HUNTER list 1
save: #139fe22a
aboard 2: gone
worked on: force 1
sounds MechWarrior 10
sounds MechWarrior 2
)"},
        {"the 'MECH BAY's MechWarriors", "the MechWarrior of a 'Mech not worked on clicked",
         R"(worked on: force 1
sounds 0x34
)",
         R"(worked on: force 1
)"},
        {"the 'MECH BAY's parts and repairs", "a weapon off",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 5 #a3ae93ab
spare part SR Missile Pack: x1 list 0 row 2
save: #8a77b749
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"the 'MECH BAY's parts and repairs", "the weapon on again",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
save: #e0a4f762
spare part SR Missile Pack: gone
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"the 'MECH BAY's parts and repairs", "a weapon let go nowhere",
         R"(sounds 0x35
sounds 0x33
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's parts and repairs", "Escape with a weapon in hand",
         R"(sounds 0x35
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's parts and repairs", "a weapon off, then let go nowhere",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 5 #a3ae93ab
spare part SR Missile Pack: x1 list 0 row 2
save: #8a77b749
sounds 0x35
sounds 0x34
sounds 0x35
sounds 0x33
)",
         SameAsModern},
        {"the 'MECH BAY's parts and repairs", "Escape with a spare part in hand",
         R"(sounds 0x35
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"the 'MECH BAY's parts and repairs", "the part on, right button",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
save: #e0a4f762
spare part SR Missile Pack: gone
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"the 'MECH BAY's parts and repairs", "a part too heavy for the 'Mech",
         R"(sounds 0x35
sounds 0x33
)",
         R"()"},
        {"the 'MECH BAY's parts and repairs", "the armour's slider to its end",
         R"(points: 1995200
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 155 #345513b8 engine 2 parts 6 #5f6d2379
save: #5304059f
)",
         R"(points: 1995200
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 155 #345513b8 engine 2 parts 6 #5f6d2379
save: #5304059f
sounds 0x35
)"},
        {"the 'MECH BAY's parts and repairs", "the armour's slider back",
         R"(points: 2000000
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
save: #ec7a1ea7
)",
         R"(points: 2000000
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
save: #ec7a1ea7
sounds 0x35
)"},
        {"the 'MECH BAY's parts and repairs", "the structure's slider to its end",
         R"(points: 1999600
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 43 #de85406c engine 2 parts 6 #5f6d2379
save: #a752a9b3
)",
         R"(points: 1999600
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 43 #de85406c engine 2 parts 6 #5f6d2379
save: #a752a9b3
sounds 0x35
)"},
        {"the 'MECH BAY's parts and repairs", "the structure's slider back",
         R"(points: 2000000
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
save: #ec7a1ea7
)",
         R"(points: 2000000
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
save: #ec7a1ea7
sounds 0x35
)"},
        {"the 'MECH BAY's parts and repairs", "the engine's slider to its end",
         R"(points: 1998500
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 0 parts 6 #5f6d2379
save: #113ba65b
)",
         R"(points: 1998500
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 0 parts 6 #5f6d2379
save: #113ba65b
sounds 0x35
)"},
        {"the 'MECH BAY's parts and repairs", "the engine's slider back",
         R"(points: 2000000
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
save: #ec7a1ea7
)",
         R"(points: 2000000
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
save: #ec7a1ea7
sounds 0x35
)"},
        {"the 'MECH BAY's parts and repairs", "REPAIR ALL short of points",
         R"(sounds 0xf
sounds 0x35
sounds 0x33
says "You do not have enough resource points to fully repair this BattleMech."
)",
         R"(sounds 0x35
sounds 0x33
says "You do not have enough resource points to fully repair this BattleMech."
)"},
        {"the 'MECH BAY's parts and repairs", "REPAIR ALL",
         R"(points: 1993300
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
save: #a1af420d
sounds 0xf
sounds 0x35
)",
         R"(points: 1993300
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
save: #a1af420d
sounds 0x35
)"},
        {"the 'MECH BAY's parts and repairs", "REFIT ALL with a spare for each",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
spare part SR Missile Pack: x2 list 0 row 49
save: #39916fcc
sounds 0xf
sounds 0x35
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
spare part SR Missile Pack: x2 list 0 row 49
save: #39916fcc
sounds 0x35
)"},
        {"the 'MECH BAY's parts and repairs", "REFIT ALL with no spares, cancelled",
         R"(sounds 0xf
sounds 0x35
says "Buy 2 parts for 820 RP."
)",
         R"(sounds 0x35
says "Buy 2 parts for 820 RP."
)"},
        {"the 'MECH BAY's parts and repairs", "REFIT ALL with no spares, answered yes",
         R"(points: 1992480
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
store part SR Missile Pack: x3 list 0 row 2
save: #4a4b935c
sounds 0xf
sounds 0x35
says "Buy 2 parts for 820 RP."
sounds 0xf
)",
         R"(points: 1992480
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
store part SR Missile Pack: x3 list 0 row 2
save: #4a4b935c
sounds 0x35
says "Buy 2 parts for 820 RP."
)"},
        {"the 'MECH BAY's parts and repairs", "REFIT ALL with none in the store, cancelled",
         R"(sounds 0xf
sounds 0x35
says "Not in the store, so these come off:
SR Missile Pack ×2"
)",
         R"(sounds 0x35
sounds 0x33
says "The following components could not be replaced: SR Missile Pack SR Missile Pack Do you wish to remove these damaged components?"
)"},
        {"the 'MECH BAY's parts and repairs", "REFIT ALL with none in the store, answered yes",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 4 #11071bc9
save: #3a49252c
sounds 0xf
sounds 0x35
says "Not in the store, so these come off:
SR Missile Pack ×2"
sounds 0xf
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 4 #11071bc9
save: #3a49252c
sounds 0x35
sounds 0x33
says "The following components could not be replaced: SR Missile Pack SR Missile Pack Do you wish to remove these damaged components?"
)"},
        {"the 'MECH BAY's parts and repairs", "REFIT ALL with one of two in the store, answered yes",
         R"(points: 1999590
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 5 #a3ae93ab
save: #1ebb9bbf
store part SR Missile Pack: gone
sounds 0xf
sounds 0x35
says "Buy 1 part for 410 RP.
Not in the store, so these come off:
SR Missile Pack"
sounds 0xf
)",
         R"(points: 1999590
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 5 #a3ae93ab
save: #1ebb9bbf
store part SR Missile Pack: gone
sounds 0x35
says "Buy 1 part for 410 RP. Not in the store, so these come off: SR Missile Pack"
)"},
        {"the 'MECH BAY's parts and repairs", "REFIT ALL with its Laser in the store and no missile packs, answered yes",
         R"(points: 1998940
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 2 #685896d9
store part Laser: x4 list 0 row 4
save: #93f2150c
sounds 0xf
sounds 0x35
says "Buy 1 part for 1,060 RP.
Not in the store, so these come off:
SR Missile Pack ×4"
sounds 0xf
)",
         R"(points: 1998940
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 2 #685896d9
store part Laser: x4 list 0 row 4
save: #93f2150c
sounds 0x35
says "Buy 1 part for 1,060 RP. Not in the store, so these come off: SR Missile Pack ×4"
)"},
        {"the 'MECH BAY's parts and repairs", "REFIT ALL short of the store's price, cancelled",
         R"(sounds 0xf
sounds 0x35
sounds 0x33
says "Not enough RP for the store's parts (820 RP).
The following components could not be replaced:
SR Missile Pack
SR Missile Pack
Do you wish to remove these damaged components?"
)",
         R"(sounds 0x35
sounds 0x33
says "The following components could not be replaced: SR Missile Pack SR Missile Pack Do you wish to remove these damaged components?"
)"},
        {"the 'MECH BAY's parts and repairs", "REFIT ALL short of the store's price, answered yes",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 4 #11071bc9
save: #129b5f90
sounds 0xf
sounds 0x35
sounds 0x33
says "Not enough RP for the store's parts (820 RP).
The following components could not be replaced:
SR Missile Pack
SR Missile Pack
Do you wish to remove these damaged components?"
sounds 0xf
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 4 #11071bc9
save: #129b5f90
sounds 0x35
sounds 0x33
says "The following components could not be replaced: SR Missile Pack SR Missile Pack Do you wish to remove these damaged components?"
)"},
        {"the 'MECH BAY's parts and repairs", "REPAIR ALL on a 'Mech not worked on",
         R"(points: 1993300
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
save: #a1af420d
worked on: force 0
sounds 0xf
sounds 0x35
)",
         R"(points: 1993300
force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
save: #a1af420d
worked on: force 0
sounds 0x35
)"},
        {"the 'MECH BAY's parts and repairs", "REFIT ALL on a 'Mech not worked on, a spare for each",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
spare part SR Missile Pack: x2 list 0 row 49
save: #acda18c7
worked on: force 0
sounds 0xf
sounds 0x35
)",
         R"(force 0: Commando A list 0 slot 0 MechWarrior 0=BEAST armour 35 #f63037f2 engine 2 parts 6 #5f6d2379
spare part SR Missile Pack: x2 list 0 row 49
save: #acda18c7
worked on: force 0
sounds 0x35
)"},
        {"BRIEFING", "BEGIN MISSION with nothing in the drop",
         R"(sounds 0xf
sounds Betty 27
sounds 0x46
)",
         R"(sounds Betty 27
)"},
        {"BRIEFING", "a ready 'Mech clicked",
         R"(worked on: force 1
sounds 0x35
sounds 0x34
)",
         R"(sounds 0x35
sounds 0x34
)"},
        {"BRIEFING", "a ready 'Mech into a slot",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379 deployed
aboard 0: BEAST assigned deployed
drop: 25 tons: 0=force 0
sounds 0x35
sounds 0x34
)",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379 deployed
aboard 0: BEAST assigned deployed
drop: 25 tons: 0=force 0
worked on: force 0
sounds 0x35
sounds 0x34
)"},
        {"BRIEFING", "a ready one onto another",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
force 1: Commando W list 4 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175 deployed
aboard 1: HUNTER assigned deployed
drop: 25 tons: 0=force 1
worked on: force 0
sounds 0x35
sounds 0x34
)",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
force 1: Commando W list 4 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175 deployed
aboard 1: HUNTER assigned deployed
drop: 25 tons: 0=force 1
worked on: force 1
sounds 0x35
sounds 0x34
)"},
        {"BRIEFING", "a slot's moved to another slot",
         R"(drop: 25 tons: 1=force 0
worked on: force 0
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"BRIEFING", "one slot's onto another's",
         R"(force 1: Commando W list 4 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
drop: 25 tons: 1=force 0
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"BRIEFING", "a slot's let go back in its slot",
         R"(sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"BRIEFING", "a ready one sent, right button",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379 deployed
aboard 0: BEAST assigned deployed
drop: 25 tons: 0=force 0
sounds 0x34
)",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379 deployed
aboard 0: BEAST assigned deployed
drop: 25 tons: 0=force 0
sounds 0x35
sounds 0x34
)"},
        {"BRIEFING", "a ready one sent holding 1",
         R"(force 1: Commando W list 4 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175 deployed
aboard 1: HUNTER assigned deployed
drop: 50 tons: 0=force 0 1=force 1
sounds 0x34
)",
         R"(force 1: Commando W list 4 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175 deployed
aboard 1: HUNTER assigned deployed
drop: 50 tons: 0=force 0 1=force 1
worked on: force 1
sounds 0x35
sounds 0x34
)"},
        {"BRIEFING", "a ready one sent holding 2",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379 deployed
aboard 0: BEAST assigned deployed
drop: 25 tons: 4=force 0
sounds 0x34
)",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379 deployed
aboard 0: BEAST assigned deployed
drop: 25 tons: 4=force 0
worked on: force 0
sounds 0x35
sounds 0x34
)"},
        {"BRIEFING", "a ready one sent holding 3",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379 deployed
aboard 0: BEAST assigned deployed
drop: 25 tons: 8=force 0
sounds 0x34
)",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379 deployed
aboard 0: BEAST assigned deployed
drop: 25 tons: 8=force 0
sounds 0x35
sounds 0x34
)"},
        {"BRIEFING", "a ready one let go nowhere",
         R"(sounds 0x35
sounds 0x34
)",
         R"(sounds 0x35
sounds 0x33
)"},
        {"BRIEFING", "a ready one let go back in READY AREA",
         R"(sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"BRIEFING", "Escape with a ready one in hand",
         R"(sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"BRIEFING", "a slot's let go nowhere",
         R"(force 1: Commando W list 4 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
aboard 1: HUNTER assigned
drop: 25 tons: 0=force 0
worked on: force 1
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"BRIEFING", "Escape with a slot's in hand",
         R"(sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"BRIEFING", "a slot's back to READY AREA",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
aboard 0: BEAST assigned
drop: 25 tons: 1=force 1
worked on: force 0
sounds 0x35
sounds 0x34
)",
         SameAsModern},
        {"BRIEFING", "a slot's sent back, right button",
         R"(force 1: Commando W list 4 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
aboard 1: HUNTER assigned
drop: 25 tons: 0=force 0
sounds 0x34
)",
         R"(force 1: Commando W list 4 slot 1 MechWarrior 1=HUNTER armour 103 #1ec6d94c engine 0 parts 6 #600be175
aboard 1: HUNTER assigned
drop: 25 tons: 0=force 0
worked on: force 1
sounds 0x35
sounds 0x34
)"},
        {"BRIEFING", "one too heavy into a slot",
         R"(sounds 0x35
sounds Betty 0
sounds 0x46
says "Too heavy: 24 tons over"
)",
         R"(worked on: force 0
sounds 0x35
sounds Betty 0
sounds 0x33
says "This unit violates mission deployment restrictions."
)"},
        {"BRIEFING", "one too heavy sent, right button",
         R"(sounds Betty 0
sounds 0x46
says "Too heavy: 24 tons over"
)",
         R"(sounds 0x35
sounds Betty 0
sounds 0x34
says "This unit violates mission deployment restrictions."
)"},
        {"BRIEFING", "one too heavy onto another",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
drop: 0 tons:
worked on: force 0
sounds 0x35
sounds Betty 0
sounds 0x46
says "Too heavy: 24 tons over"
)",
         R"(force 0: Commando A list 4 slot 0 MechWarrior 0=BEAST armour 163 #4e15c17e engine 0 parts 6 #5f6d2379
drop: 0 tons:
worked on: force 1
sounds 0x35
sounds Betty 0
sounds 0x33
says "This unit violates mission deployment restrictions."
)"},
        {"BRIEFING", "one with a damaged engine",
         R"(sounds 0x35
says "'Mech cannot be deployed with damaged engine. Engine must be repaired in MechBay."
)",
         R"(worked on: force 0
sounds 0x35
says "'Mech cannot be deployed with damaged engine. Engine must be repaired in MechBay."
)"},
        {"BRIEFING", "one sent with no slot open",
         R"(sounds 0x46
says "No open slot"
)",
         R"(worked on: force 1
sounds 0x35
sounds 0x34
)"},
        {"BRIEFING", "BEGIN MISSION with the drop too heavy",
         R"(sounds 0xf
sounds Betty 27
sounds 0x46
)",
         R"(sounds Betty 27
)"},
        {"BRIEFING", "BEGIN MISSION with more units than allowed",
         R"(sounds 0xf
sounds 0x33
says "Current inventory of 'Mechs and vehicles is 51. Maximum is 50. You must sell back at least 1 units before deployment."
)",
         R"(sounds 0x33
says "Current inventory of 'Mechs and vehicles is 51. Maximum is 50. You must sell back at least 1 units before deployment."
)"},
    });
    // clang-format on
}
