// What Map Features listed before its lists were apart from Windows' pane (0.9.5): each page's sides and variants, then each
// kind's pictures, how many and the first and last; and the matches of five searches. See EditorWindowTests.cpp.

/// <summary>A match's map of Port Arthur's tiles.</summary>
constexpr std::string_view PortArthurPages = R"(Terrains
  13, Dirt to Crops 2
Overlays
  10, Forest to Bridge 2
Force
  Bridge: 2
  Dirt Road: 15
  Forest: 9
  Heavy Wall: 15
  Paved Road: 15
  Regular Wall: 15
  Rocks: 1
  Runway: 6
  Wooden Wall: 15
Buildings
  (Team 1, Team 2, Third side, Neutral)
  BaseMaker: 15, Auxiliary Power to Main Power (Off)
  Commercial: 5, Chemical Plant to Relay Station
  Explosive Objects: 7, Fuel Tank to Team 2 (Enemy) Mines
  Incidental: 17, Barrels to Runway Lights
  Industrial: 9, Factory to Processing Plant
  Landscape: 15, Large Tree A to Large Rock
  Military Buildings I: 10, Command Station to Seismic Sensor
  Military Buildings II: 7, Blast Deflector to Sabutai Omnifighter
  Mission Objectives: 8, Air Control Tower to Orbital Gun
  Multiplayer Objectives: 3, Artillery Crate to Indestructible Headquarters
  Offices: 9, Large Office Building to Small Office Building
  Residential: 11, Farmhouse to Two-Story Flat
  Rural: 7, Barn to Silo
  Salvage: 5, Component Warehouse to Resource Warehouse
  Turrets: 10, Cannon Turret to Turret Control
  Urban: 12, City Hall to Waste Processor
  BaseMaker (Cermak): 11, Auxiliary Power to Turret Control (Heavy)
  Craters & Vents (Cermak): 15, Crater--Ash to Vent D--Sand
  Explosive Objects (Cermak): 9, Fuel Tank to Pressure Tank
  Incidental (Cermak): 1, Windmill
  Industrial (Cermak): 8, Factory to Relay Station
  Military Buildings I (Cermak): 6, Beacon to Watch Tower
  Military Buildings II (Cermak): 4, Elemental Barracks to Mission Control
  Mission Objectives (Cermak): 10, Air Control Tower to Targeting Array
  Multiplayer Objectives (Cermak): 3, Artillery Crate to Indestructible Headquarters
  Residential (Cermak): 2, Large Habitat to Small Habitat
  Rocks (Cermak): 10, Boulder A to Rocks
  Ruins (Cermak): 5, Large Ruin to Small Skeletal
  Salvage (Cermak): 3, Component Vault to Container Stack
  Trees (Cermak): 12, Tree A to Tree H (Dead)
  Turrets (Cermak): 7, Artillery Turret to Pop-up Missile Turret--Sand
Units
  (Team 1, Team 2, Third side, A, W, J)
  Mechs: Clan: 11, Cougar to Vulture
  Mechs: IS Heavy & Assault: 5, Atlas to Mauler
  Mechs: IS Light & Medium: 8, Bushwhacker to Stiletto
  Vehicles: Large Tanks: 10, Alacorn to Von Luckner
  Vehicles: Other: 33, Ambulance to Ammo Truck
  Vehicles: Small Tanks: 11, APC to Elemental Carrier
)";

constexpr std::string_view PortArthurMatches = R"("turret"
  Buildings › BaseMaker: 1, Turret Control
  Buildings › Turrets: 10, Turret Control to Pop-up Missile Turret--Grass
  Buildings › BaseMaker (Cermak): 2, Turret Control to Turret Control (Heavy)
  Buildings › Incidental: 1, Missile Turret (Inert)
  Buildings › Turrets (Cermak): 7, Artillery Turret to Pop-up Missile Turret--Sand
"mad cat"
  Units › Mechs: Clan: 1, Mad Cat
"wall"
  Overlays: 3, Regular Wall to Heavy Wall
  Force › Heavy Wall: 15
  Force › Regular Wall: 15
  Force › Wooden Wall: 15
"elemental"
  Buildings › Military Buildings II: 1, Elemental Barracks
  Buildings › Military Buildings II (Cermak): 1, Elemental Barracks
  Units › Vehicles: Small Tanks: 1, Elemental Carrier
"nothing is called this"
)";

/// <summary>A solo mission's map of Cermak's tiles.</summary>
constexpr std::string_view CermakPages = R"(Terrains
  13, Ash to Tarmac 2
Overlays
  10, Forest to Bridge 2
Force
  Bridge: 2
  Fissure: 15
  Forest: 9
  Heavy Wall: 15
  Regular Wall: 15
  Road: 15
  Rocks: 1
  Runway: 6
  Wooden Wall: 15
Buildings
  (Allied, Enemy, Neutral)
  BaseMaker: 14, Auxiliary Power to Main Power (Off)
  Craters & Vents: 15, Crater--Ash to Vent D--Sand
  Explosive Objects: 11, Fuel Tank to Team 2 (Enemy) Mines
  Incidental: 11, Barrels to Runway Lights
  Industrial: 8, Factory to Relay Station
  Military Buildings I: 7, Beacon to Seismic Sensor
  Military Buildings II: 6, Blast Deflector to Sabutai Omnifighter
  Mission Objectives: 11, Air Control Tower to Targeting Array
  Multiplayer Objectives: 3, Artillery Crate to Indestructible Headquarters
  Residential: 2, Large Habitat to Small Habitat
  Rocks: 12, Boulder A to Large Rock
  Ruins: 5, Large Ruin to Small Skeletal
  Salvage: 3, Component Vault to Container Stack
  Trees: 14, Tree A to Dead Forest
  Turrets: 12, Artillery Turret to Turret Control (Heavy)
  BaseMaker (Port Arthur): 13, Auxiliary Power to Auxiliary Power (Off)
  Commercial (Port Arthur): 5, Chemical Plant to Relay Station
  Explosive Objects (Port Arthur): 5, Fuel Tank to Pressure Tank
  Incidental (Port Arthur): 7, Billboard to Windmill
  Industrial (Port Arthur): 9, Factory to Processing Plant
  Landscape (Port Arthur): 12, Large Tree A to Tall Tree
  Military Buildings I (Port Arthur): 9, Command Station to Camouflage Net
  Military Buildings II (Port Arthur): 5, Crew Barracks to Mission Control
  Mission Objectives (Port Arthur): 7, Air Control Tower to Orbital Gun
  Multiplayer Objectives (Port Arthur): 3, Artillery Crate to Indestructible Headquarters
  Offices (Port Arthur): 9, Large Office Building to Small Office Building
  Residential (Port Arthur): 11, Farmhouse to Two-Story Flat
  Rural (Port Arthur): 7, Barn to Silo
  Salvage (Port Arthur): 5, Component Warehouse to Resource Warehouse
  Turrets (Port Arthur): 6, Pop-up Cannon Turret--Dirt to Pop-up Missile Turret--Grass
  Urban (Port Arthur): 12, City Hall to Waste Processor
Units
  (Allied, Enemy, A, W, J)
  Mechs: Clan: 11, Cougar to Vulture
  Mechs: IS Heavy & Assault: 5, Atlas to Mauler
  Mechs: IS Light & Medium: 8, Bushwhacker to Stiletto
  Vehicles: Large Tanks: 10, Alacorn to Von Luckner
  Vehicles: Other: 33, Ambulance to Ammo Truck
  Vehicles: Small Tanks: 11, APC to Elemental Carrier
  Infantry: 1, Elemental
)";
