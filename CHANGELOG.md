# Redux HD's Releases

What each version of MechCommander Redux HD brought, newest first. [CHANGES.md](CHANGES.md) lists everything changed
from the original game, and the [README](README.md#what-redux-hd-adds) what Redux HD adds.

<!--
Each version's entry is that release's notes: the game's UPDATE page shows it (in capitals, in the game's own font),
and so do the Mac's update and the GitHub release. So: plain text, "- " for a list, no links or other Markdown, and
only the characters on a keyboard. The release script takes the entry under the heading of the release's version
(version.json) and refuses a release without one.
-->

## 0.9.8

- Mods: Put a mod in the new Mods folder and turn it on from the main menu (single player only for now). Updates leave your mods alone
- Mods: Use several at once. Drag them into order, and the higher one wins
- Mods: Your saves keep their mods, even if you turn one off later
- Map editor: Open and change the original campaigns' missions and the solo missions, scripts included
- Map editor: Scripts are now events you can see and edit
- Gameplay: Mechs given a jump waypoint together land apart and no longer hurt each other
- Gameplay: CTRL no longer gets stuck after you let go of it
- Gameplay: Fixed a crash when a unit lost its way ("Bad Move Goal")
- Prometheus: Cleopatra and Leya no longer call themselves Isis
- Performance: If the graphics card runs out of memory as a mission loads, the game tries again and takes you back to the briefing instead of closing
- Reports: Freezes and sudden closings are now reported, so we can fix them
- Numerous other bugfixes

## 0.9.7

- Linux: The game now runs on Linux in a convenient AppImage
- Co-op: A TRADE screen. Give or trade 'Mechs, vehicles, MechWarriors, parts and RP
- Co-op: Borrow RP or lease a Mad Cat from ComStar, for a price
- Gameplay: Your units walk and run through forest that has burned down and walls that have been knocked down
- Gameplay: A killing hit always kills the pilot again. The last health bar is a last stand
- Gameplay: Units stop shooting at a unit that has left the map
- Gameplay: On Windows 11 laptops, hold SPACE and tap the touchpad to make a unit run
- Darkest Hours: The venerable Monkeydude104, scholar of crates and liberator of salvage, has mended the first mission. Crate Group West can at last be captured
- Prometheus: Two crates that couldn't be captured now can be (Clan missions 19 and 22)
- Interface: A MechWarrior's rank no longer covers a long callsign
- Performance: Shorter freezes on PCs without Vulkan
- Map editor: Build a campaign in its own window, with no text files
- Map editor: A mistake in a mission's script is explained, and no longer closes the game
- Numerous other bugfixes

## 0.9.6

- Interface: The original mission results screen is back in Classic
- Map editor: Dragged out of 1998 into something closer to modern day. It's easier to use (+capable of working with your fav agent via cli)
- Map editor: Now on Mac too
- Map editor: Easily edit mech / vehicle loadouts
- Map editor: Copy and paste, and orders one after another
- Map editor: Improved script events, including reinforcements, artillery strikes, and groundwork for future items
- Map editor: Up to 232 computer units on a solo map (was 45)
- Map editor: Computer units can attack walls
- Map editor: Share a map or a whole campaign as one file
- Co-op: Expanded coop campaigns to the extended fan campaigns. Consider them early beta. Share feedback on balance.
- Co-op: A SALVAGE tab beside CHAT during battle
- MC: Major Piotrev's lance no longer shows up early (Operation 3)
- DSC Raid: Fixed a crash when picking up a MechWarrior
- Darkest Hours: Short range mechs fire when told to attack
- Multiplayer: Four new community maps: Badlands by Doc Halloween, Hit and Run by Mechcom and RizZen, Circles by Arc2055, and Valley of the Shadow of Death by Skunk
- Braking has been removed - contact us on Discord or GitHub if you feel strongly about this
- Graphics: PPC bolts leave from the end of the barrel
- Performance: Easier on Apple Silicon, particularly for MacBook Airs
- Performance: You can adjust your resolution in preferences
- Performance: VSync can be turned off in Preferences
- Seeing stutters? ALT+L records a frame log to go with your anonymous reports
- Numerous other bugfixes

## 0.9.5

- Co-op: fixed captures only working for the host
- Co-op: no more hitches when buying, refitting or repairing between missions
- Co-op: two players can share the third lance on missions that have one
- Interface: tweaks to range ring visibility
- Interface: jump range ring while aiming a jump, and range rings can stay on with one press of V
- Interface: REFIT ALL in the Classic Mech Bay can buy missing parts
- Gameplay: fixed lances that ignored orders
- Multiplayer: chat carries from the lobby into battle, and you can scroll back through it
- Multiplayer: hosts can remove an idle player during planning (right-click their name)
- Multiplayer: quicker orders and shots, and faster recovery when the host drops
- Multiplayer: rooms stay open when the host leaves
- Performance: rain and snow over forests no longer slow the game down
- Map editor: bug fixes
- Numerous other bugfixes

## 0.9.4

- Fixed co-op bug preventing co-op in expansion campaign
- Fixed co-op bug to keep rooms open between missions
- Performance improvements on non-Vulkan PCs
- Fixes to assets in LosTech campaign
- Map editor bug fixes
- Numerous other bugfixes

## 0.9.3

- Big performance improvements on PCs without Vulkan.
- Numerous bugfixes. Thanks for the reports -- keep em coming!
- From 0.9.2: Fixed a crash when loading a save made with the minimap on DATA.
- From 0.9.2: Range rings (V) show each weapon's real reach.

## 0.9.2

- Fixed a crash when loading a save made with the minimap on DATA.
- Performance improvements for those not running HD art.
- Improved installer.
- Range rings (V) show each weapon's real reach.
- Removed JJ glitch.
- Other bugfixes.
- From 0.9.1: Maximize the window to play full screen (or FULL SCREEN in Preferences).
- From 0.9.1: Quick load (F8) asks first when the save is from another mission.

## 0.9.1

- Maximize the window to play full screen (or FULL SCREEN in Preferences).
- Quick load (F8) asks first when the save is from another mission.
- Range rings (V) now work without HD art.
- Other bugfixes.
- Multiplayer cleanup: ping and HD rooms with MechCommander Online.
- From 0.9.0: Quick save/Quick load in-mission (F6/F8/Pause menu).
- From 0.9.0: Better pathfinding (toggleable in prefs).

## 0.9.0

- Quick save/Quick load in-mission now available (F6/F8/Pause menu)
- Better pathfinding (toggleable in prefs)
- Other bugfixes

## 0.8.6

- Mech movement is fixed and true to the original game.
- Classic interface refreshed for modern screens - briefing, purchasing, and mech bay as you remember.
- Co-op campaigns for the original MechCommander and MechCommander Gold.
- New tech base: All, with both Inner Sphere and Clan 'Mechs and parts, in multiplayer and, as an option, in
  campaigns.
- Community campaigns built in and cleaned up, most bugs addressed: Darkest Hours, Exodus & Turncoat, X-Ray & DSC Raid,
  Xenocide & Bengal Lancers, Prometheus, LosTech and The Repulse.
- Range rings: press V to see your weapon ranges.
- LOAD GAME shows saves by campaign.
- REMATCH as an available option for some multiplayer.
- Map editor now supports a third team, 256 units a match, substantial performance improvements and native generation
  of HD maps.
- Linux/Steam Deck: Redux HD is confirmed to run under Proton!
- 1998 cheat codes typed before a mission work again.
- Fix for mech arms being drawn over its torso in some orientations.
- Faster map check in multiplayer.
- Multiplayer fixes.
- Store fixes: every part on a store's list is for sale, and each spare part has its own row.

- We've found a Star League cache and unearthed three multiplayer missions never released before: Starbase (the
  largest MCG map ever released!), Over the Top and Clan Field Base. Consider them beta tests.
- Updated some multiplayer maps at the request of their creator.
- Cleaned up the match results page.
- Performance optimizations.

- Three of 1998's unreleased multiplayer maps: Achilles, Big Base Tango and Backwoods Deathmatch.
- Improved scrolling (including touch)
- Alt+Enter switches full screen on every screen.
- Fix for the cursor in Original Cinema.
- Fix for the map panel closing on Alt+Tab.
- Fix for a crash after an error message.
- Multiplayer fixes.

- All new menus. Every screen is remade and set for the future.
- Most screens support fast keyboard navigation.
- CONTINUE on the main menu puts you straight back into your latest game, and CAMPAIGNS shows how far you are in each.
- Pause in a battle changes your settings without leaving the mission.
- Multiplayer improvements - including MCO integration
- Community multiplayer maps by RizZen, Erratic Cheese, Harv and Belt Pirates Planetary, Safire, RoniN, Ronin-Prime,
  Big-T, Vereth, RoadDogg, Raven The Monk, Onionbag, LnWolf666, JEST3R, GS-ShanghaiWolf, Crazybolt and others
- A repaired mech walks out of its repair bay by itself (Single player only for now)
- Various fixes

For those updating from 0.6.8 or earlier, this is a two-part update: INSTALL downloads version 0.8.6, then press UPDATE
on the main menu for the new HD art (7.8 GB, or 4.8 GB for the smaller set), and RESTART when it's done.
- Remade HD art
- Substantial performance improvements

## 0.8.2

- We've found a Star League cache and unearthed three multiplayer missions never released before: Starbase, Over the
  Top and Clan Field Base. Consider them beta tests.
- Starbase is the biggest multiplayer map ever released: both teams race through a renegade Clan starbase to its landing
  pad, take the air control tower and hold it when time runs out, against each other and the garrison.
- Updated some multiplayer maps at the request of their creator.
- Cleaned up the match results page.
- Units given a long move no longer stop partway.
- Performance optimizations.
- Fix for the cursor's colours after a movie.
- Multiplayer fixes.

- Three of 1998's unreleased multiplayer maps: Achilles, Big Base Tango and Backwoods Deathmatch.
- Improved scrolling (including touch)
- Alt+Enter switches full screen on every screen.
- Fix for the cursor in Original Cinema.
- Fix for the map panel closing on Alt+Tab.
- Fix for a crash after an error message.
- Multiplayer fixes.

- All new menus. Every screen is remade and set for the future.
- Most screens support fast keyboard navigation.
- CONTINUE on the main menu puts you straight back into your latest game, and CAMPAIGNS shows how far you are in each.
- Pause in a battle changes your settings without leaving the mission.
- Multiplayer improvements - including MCO integration
- Community multiplayer maps by RizZen, Erratic Cheese, Harv and Belt Pirates Planetary, Safire, RoniN, Ronin-Prime,
  Big-T, Vereth, RoadDogg, Raven The Monk, Onionbag, LnWolf666, JEST3R, GS-ShanghaiWolf, Crazybolt and others
- A repaired mech walks out of its repair bay by itself (Single player only for now)
- Various fixes

For those updating from 0.6.8 or earlier, this is a two-part update: INSTALL downloads version 0.8.2, then press UPDATE
on the main menu for the new HD art (7.8 GB, or 4.8 GB for the smaller set), and RESTART when it's done.
- Remade HD art
- Substantial performance improvements

## 0.8.1

- Three of 1998's unreleased match maps: Achilles, Big Base Tango and Backwoods Deathmatch.
- Improved scrolling (including touch)
- Alt+Enter switches full screen on every screen.
- Fix for the cursor in Original Cinema.
- Fix for the map panel closing on Alt+Tab.
- Fix for a crash after an error message.
- Multiplayer fixes.

- All new menus. Every screen is remade and set for the future.
- Most screens support fast keyboard navigation.
- CONTINUE on the main menu puts you straight back into your latest game, and CAMPAIGNS shows how far you are in each.
- Pause in a battle changes your settings without leaving the mission.
- Multiplayer improvements - including MCO integration
- Community multiplayer maps by RizZen, Erratic Cheese, Harv and Belt Pirates Planetary, Safire, RoniN, Ronin-Prime,
  Big-T, Vereth, RoadDogg, Raven The Monk, Onionbag, LnWolf666, JEST3R, GS-ShanghaiWolf, Crazybolt and others
- A repaired mech walks out of its repair bay by itself (Single player only for now)
- Various fixes

For those updating from 0.6.8 or earlier, this is a two-part update: INSTALL downloads version 0.8.1, then press UPDATE
on the main menu for the new HD art (7.8 GB, or 4.8 GB for the smaller set), and RESTART when it's done.
- Remade HD art
- Substantial performance improvements

## 0.8.0

- All new menus. Every screen is remade and set for the future.
- Most screens support fast keyboard navigation.
- CONTINUE on the main menu puts you straight back into your latest game, and CAMPAIGNS shows how far you are in each.
- Pause in a battle changes your settings without leaving the mission.
- Multiplayer improvements - including MCO integration
- Community multiplayer maps by RizZen, Erratic Cheese, Harv and Belt Pirates Planetary, Safire, RoniN, Ronin-Prime,
  Big-T, Vereth, RoadDogg, Raven The Monk, Onionbag, LnWolf666, JEST3R, GS-ShanghaiWolf, Crazybolt and others
- A repaired mech walks out of its repair bay by itself (Single player only for now)
- Various fixes

For those updating from 0.6.8 or earlier, this is a two-part update: INSTALL downloads version 0.8.0, then press UPDATE
on the main menu for the new HD art (7.8 GB, or 4.8 GB for the smaller set), and RESTART when it's done.
- Remade HD art
- Substantial performance improvements

## 0.7.3

- Fix for a visual issue with some standing mechs.
- Fix for HD colours at higher Brightness.
- Fix for missing buildings.
- Fix for Radeon cards.

This is a two-part update.
- First, INSTALL downloads version 0.7.3. When it's done, press RESTART.
- Then press UPDATE on the main menu to watch the new HD art download, sized for your computer: 7.8 GB, or 4.7 GB for
  the smaller set.
- When the art is done, press RESTART, and you're ready to play.

- HD art remade: mechs, vehicles, buildings, trees, the ground, the menus and the briefing maps are sharper and more
  detailed.
- HD voices: cleaner and louder, and heard over the battle.
- SMOOTH MOTION in HD OPTIONS: walking mechs and the scrolling view move smoothly instead of a whole pixel at a time.
  On by default.
- Smoother scrolling and zooming, with fewer pauses and nothing popping in at the screen's edge.
- Faster at night and in the rain.
- HD ART SIZE in HD OPTIONS: a smaller set for computers with less memory, 4.8 GB instead of 7.8.
- BRAKING: mechs moved together halt a cell apart, as in the original.
- Night mode, in testing: units see half as far, and LIGHTS (N) turns their headlights off or on.
- MATCH OPTIONS: MOST SKILLED PILOT, and a ban on each kind of weapon.
- Up to 200 mechs and vehicles outside a match (was 100).
- The main menu shows the version you're running.
- Many crashes fixed.
- Multiplayer cleanup: match continues after host leaves, reallocation of mechs after a player leaves, ability to
  rematch, a check box for a private game, other bug fixes and enhancements.

## 0.7.2

- Fix for missing buildings.
- Fix for Radeon cards.

This is a two-part update.
- First, INSTALL downloads version 0.7.2. When it's done, press RESTART.
- Then press UPDATE on the main menu to watch the new HD art download, sized for your computer: 7.3 GB, or 4.3 GB for
  the smaller set.
- When the art is done, press RESTART, and you're ready to play.

- HD art remade: mechs, vehicles, buildings, trees, the ground, the menus and the briefing maps are sharper and more
  detailed.
- HD voices: cleaner and louder, and heard over the battle.
- SMOOTH MOTION in HD OPTIONS: walking mechs and the scrolling view move smoothly instead of a whole pixel at a time.
  On by default.
- Smoother scrolling and zooming, with fewer pauses and nothing popping in at the screen's edge.
- Faster at night and in the rain.
- HD ART SIZE in HD OPTIONS: a smaller set for computers with less memory, 4.8 GB instead of 7.8.
- BRAKING: mechs moved together halt a cell apart, as in the original.
- Night mode, in testing: units see half as far, and LIGHTS (N) turns their headlights off or on.
- MATCH OPTIONS: MOST SKILLED PILOT, and a ban on each kind of weapon.
- Up to 200 mechs and vehicles outside a match (was 100).
- The main menu shows the version you're running.
- Many crashes fixed.
- Multiplayer cleanup: match continues after host leaves, reallocation of mechs after a player leaves, ability to
  rematch, a check box for a private game, other bug fixes and enhancements.

## 0.7.1

- Fix for Radeon cards.

This is a two-part update.
- First, INSTALL downloads version 0.7.1. When it's done, press RESTART.
- Then press UPDATE on the main menu to watch the new HD art download, sized for your computer: 7.3 GB, or 4.3 GB for
  the smaller set.
- When the art is done, press RESTART, and you're ready to play.

- HD art remade: mechs, vehicles, buildings, trees, the ground, the menus and the briefing maps are sharper and more
  detailed.
- HD voices: cleaner and louder, and heard over the battle.
- SMOOTH MOTION in HD OPTIONS: walking mechs and the scrolling view move smoothly instead of a whole pixel at a time.
  On by default.
- Smoother scrolling and zooming, with fewer pauses and nothing popping in at the screen's edge.
- Faster at night and in the rain.
- HD ART SIZE in HD OPTIONS: a smaller set for computers with less memory, 4.8 GB instead of 7.8.
- BRAKING: mechs moved together halt a cell apart, as in the original.
- Night mode, in testing: units see half as far, and LIGHTS (N) turns their headlights off or on.
- MATCH OPTIONS: MOST SKILLED PILOT, and a ban on each kind of weapon.
- Up to 200 mechs and vehicles outside a match (was 100).
- The main menu shows the version you're running.
- Many crashes fixed.
- Multiplayer cleanup: match continues after host leaves, reallocation of mechs after a player leaves, ability to
  rematch, a check box for a private game, other bug fixes and enhancements.

## 0.7.0

This is a two-part update.
- First, INSTALL downloads version 0.7.0. When it's done, press RESTART.
- Then press UPDATE on the main menu to watch the new HD art download, sized for your computer: 7.3 GB, or 4.3 GB for
  the smaller set.
- When the art is done, press RESTART, and you're ready to play.

- HD art remade: mechs, vehicles, buildings, trees, the ground, the menus and the briefing maps are sharper and more
  detailed.
- HD voices: cleaner and louder, and heard over the battle.
- SMOOTH MOTION in HD OPTIONS: walking mechs and the scrolling view move smoothly instead of a whole pixel at a time.
  On by default.
- Smoother scrolling and zooming, with fewer pauses and nothing popping in at the screen's edge.
- Faster at night and in the rain.
- HD ART SIZE in HD OPTIONS: a smaller set for computers with less memory, 4.8 GB instead of 7.8.
- BRAKING: mechs moved together halt a cell apart, as in the original.
- Night mode, in testing: units see half as far, and LIGHTS (N) turns their headlights off or on.
- MATCH OPTIONS: MOST SKILLED PILOT, and a ban on each kind of weapon.
- Up to 200 mechs and vehicles outside a match (was 100).
- The main menu shows the version you're running.
- Many crashes fixed.
- Multiplayer cleanup: match continues after host leaves, reallocation of mechs after a player leaves, ability to
  rematch, a check box for a private game, other bug fixes and enhancements.

## 0.6.8

- Fixed: the game could crash on a match's results screen when the host left, or on Windows while it was minimised.
- Fixed: after a save that couldn't be loaded, the campaign's screens could crash the game. The load screen now says
  so, and a damaged save can no longer make the game hang.
- Fixed: without a sound device, the operation briefing no longer waits forever.
- Fixed: a second click on OPERATION BRIEFING restarts its movie instead of stopping it.
- Fixed: in multiplayer, a match whose mission won't load, or whose host leaves as it starts, takes you back to the
  games, where the game quit or waited forever.
- HD art: the menus drawn again, with sharper words and buttons, new metal and stone textures and clearer briefing
  maps.
- HD: water at the edge of the fog of war no longer flickers; its waves move, dimmed.
- Faster: much faster at night and in the rain, with the drawing on a thread of its own. On Windows the HD movies take
  a third of the CPU, and the first start's black screen is shorter.
- The main menu shows the version you're running.
- Fixed: the game could crash as a Hollander or an Atlas fell over. The fall is now drawn from the mech's own art.
- Fixed: with HD art on, the game could crash as some mechs moved, such as a limping Thor or Hunchback.
- Fixed: a right-click on a mech or vehicle in your inventory crashed the game.
- Fixed: a game started from a launcher no longer crashes when you quit on the match's results screen.
- Fixed: in multiplayer, a joining game can no longer add extra players or send oversized messages, and a short chat
  message, or one from a player who just left, no longer crashes the game.
- Night mode is in testing, to see how the community likes it: at night units see half as far, and their headlights
  light the way but show them to the enemy. LIGHTS (N) turns the selected units' headlights off or on.
- MATCH OPTIONS: MOST SKILLED PILOT, and a ban on each kind of weapon.
- Smoother: mechs' legs between frames at any frame rate, guests' mechs walking as the host's do, a falling tree that
  no longer vanishes, sensor blips at the original's pace.
- Faster: the HD movies, art, weather and sound do more of their work away from the game.
- Windows: from 0.6.1 or earlier, this update runs the setup once; after it, the game puts its own updates in place,
  even when a launcher started it.
- Multiplayer cleanup: match continues after host leaves, reallocation of mechs after a player leaves, ability to
  rematch, other bug fixes and enhancements.

## 0.6.3

- Fixed: the game could crash as a Hollander or an Atlas fell over. The fall is now drawn from the mech's own art.
- Fixed: with HD art on, the game could crash as some mechs moved, such as a limping Thor or Hunchback.
- Fixed: a right-click on a mech or vehicle in your inventory crashed the game.
- Fixed: a game started from a launcher no longer crashes when you quit on the match's results screen.
- Fixed: in multiplayer, a joining game can no longer add extra players or send oversized messages, and a short chat
  message, or one from a player who just left, no longer crashes the game.
- Night mode is in testing, to see how the community likes it: at night units see half as far, and their headlights
  light the way but show them to the enemy. LIGHTS (N) turns the selected units' headlights off or on.
- MATCH OPTIONS: MOST SKILLED PILOT, and a ban on each kind of weapon.
- Smoother: mechs' legs between frames at any frame rate, guests' mechs walking as the host's do, a falling tree that
  no longer vanishes, sensor blips at the original's pace.
- Faster: the HD movies, art, weather and sound do more of their work away from the game.
- Windows: this update still runs the setup once; after it, the game puts its own updates in place, even when a
  launcher started it.
- Multiplayer cleanup: match continues after host leaves, reallocation of mechs after a player leaves, ability to
  rematch, other bug fixes and enhancements.

## 0.6.2

- Fixed: the game could crash as a Hollander or an Atlas fell over. The fall is now drawn from the mech's own art.
- Fixed: with HD art on, the game could crash as some mechs moved, such as a limping Thor or Hunchback.
- Fixed: a right-click on a mech or vehicle in your inventory crashed the game.
- Fixed: a game started from a launcher no longer crashes when you quit on the match's results screen.
- Fixed: in multiplayer, a joining game can no longer add extra players or send oversized messages, and a short chat
  message, or one from a player who just left, no longer crashes the game.
- Night mode is in testing, to see how the community likes it: at night units see half as far, and their headlights
  light the way but show them to the enemy. LIGHTS (N) turns the selected units' headlights off or on.
- MATCH OPTIONS: MOST SKILLED PILOT, and a ban on each kind of weapon.
- Smoother: mechs' legs between frames at any frame rate, guests' mechs walking as the host's do, a falling tree that
  no longer vanishes, sensor blips at the original's pace.
- Faster: the HD movies, art, weather and sound do more of their work away from the game.
- Windows: this update still runs the setup once; after it, the game puts its own updates in place, even when a
  launcher started it.
- Multiplayer cleanup: match continues after host leaves, reallocation of mechs after a player leaves, ability to
  rematch, other bug fixes and enhancements.

## 0.6.1

- Fixed: with HD art on, the game could crash as some mechs moved, such as a limping Thor or Hunchback.
- Fixed: a right-click on a mech or vehicle in your inventory crashed the game.
- Night mode is in testing, to see how the community likes it: at night units see half as far, and their headlights
  light the way but show them to the enemy. LIGHTS (N) turns the selected units' headlights off or on.
- MATCH OPTIONS: MOST SKILLED PILOT, and a ban on each kind of weapon.
- Smoother: mechs' legs between frames at any frame rate, guests' mechs walking as the host's do, a falling tree that
  no longer vanishes, sensor blips at the original's pace.
- Faster: the HD movies, art, weather and sound do more of their work away from the game.
- Multiplayer cleanup: match continues after host leaves, reallocation of mechs after a player leaves, ability to
  rematch, other bug fixes and enhancements.

## 0.6.0

- Fixed: a right-click on a mech or vehicle in your inventory crashed the game.
- Night mode is in testing, to see how the community likes it: at night units see half as far, and their headlights
  light the way but show them to the enemy. LIGHTS (N) turns the selected units' headlights off or on.
- MATCH OPTIONS: MOST SKILLED PILOT, and a ban on each kind of weapon.
- Smoother: mechs' legs between frames at any frame rate, guests' mechs walking as the host's do, a falling tree that
  no longer vanishes, sensor blips at the original's pace.
- Faster: the HD movies, art, weather and sound do more of their work away from the game.
- Multiplayer cleanup: match continues after host leaves, reallocation of mechs after a player leaves, ability to
  rematch, other bug fixes and enhancements.

## 0.5.2

- Fixed: a right-click on a mech or vehicle in your inventory crashed the game.

## 0.5.1

- An overhaul of the code underneath, with bug fixes, courtesy of RevenantBob.
- The Windows setup, when you choose your own copy of MechCommander Gold, now says that Redux HD takes it over, and
  how to leave it as it is.

## 0.5.0

The first release of Redux HD, on Windows and the Mac, with MechCommander Gold included.

- HD art, sound and movies: the units, buildings, ground, effects and menus sharper, from the HD pack.
- Light: shots, fires and explosions light the battlefield; dusk and night, with headlights; the sun's relief,
  softer shadows, drifting clouds and forests swaying in the wind.
- Weather: rain, thunder and lightning, snow and blizzards, with puddles and settling snow.
- Effects: flecks, debris, smoke, splashes and screen shake; footprints and craters that stay.
- Mechs turn smoothly, and BRAKING brings them to a halt as the original's art draws it.
- MATCH OPTIONS for multiplayer: the weather and time of day everyone plays in, braking, and artillery, probes,
  sensors and mines on or off.
- The Mission Editor sets a mission's time of day and weather.
- UPDATE on the main menu updates the game and its files together, downloading only what changed; INTERFACE SIZE
  on the Preferences screen.
