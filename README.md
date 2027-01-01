# D1x-Redux-GL SLikeNet 1.2: Update News

Compatible with [D1x Raytracer](https://github.com/rethinkalot/D1x-Raytracer/tree/D1x-Pairity-WorkBranch): both games share one multiplayer protocol, so Redux and Raytracer players can play in the same match.

## Multiplayer

- **Hardened Against Tampering**
Text and settings from other players and hosts are now checked: hostile names, bad game settings and oversized packets can't crash your game.

- **D1x-SLikeNet 1.1 Plays With Redux 1.1 and 1.2**
It joins and hosts Redux 1.1 and 1.2 games (Redux 1.2 players cannot observe a SLikeNet host yet), with plain UDP as the fallback when a SLikeNet link cannot come up. The host option SLikeNet only allows 90 packets per second but turns Redux 1.1 players away; without it the limit is 40. UPnP opens UDP 42424 on your router if UPnP is switched on.

- **D1x-SLikeNet 1.2: SLikeNet Only, No UDP Fallback**
The game runs over the SLikeNet lane after the menu and there is no plain UDP fallback, so a player whose link fails is reported and removed. Only approved PIG files can join. Not compatible with Redux or the 1.1 build.

- **Faster, steadier netcode.** In-game traffic now runs over SLikeNet for ship positions and combat actions. Lobby, joining, discovery and observers share the same single port (42424 by default), so there is nothing extra to open.
- **Real delivery modes.** Late or out-of-order position packets are dropped and the newest wins. Important game data is delivered reliably and in order, and the rest stays unreliable. The acknowledgement counter is now 32-bit, so long games don't wrap it.
- **Up to 90 packets per second.** The Packets Per Second setting (10-90) now holds its target even when frames run late.
- **Up to 360 FPS.** Higher frame rates are supported, with smoothing so motion stays fluid between network updates.
- **Better NAT behavior.** Joiners connect out to lower-numbered players and the host. Observers connect to the host only. Each connection is set up with a token-checked handshake.
- **Link Status In Everyone's Chat**
Each player's SLikeNet link results show on their HUD and in every player's chat, starting with "SLikeNet Link Success: name" when a link comes up.
- **Link Failure Reasons**
"Link Failure:name reason" says why a link didn't come up: no dial, no reply, no hello, full or no lane. Traffic with that player uses plain UDP.
- **Link Drop Warning**
"Peer Link Dropped:name" shows when a working link goes down mid-game while that player is still in it.
- **Clear failure if the port is busy.** SLikeNet retries the port 10 times, 50 ms apart. If it still can't bind, hosting or joining fails instead of quietly running without it.
- **Pausing is safe.** Nobody is dropped for going quiet. A host or player sitting in a menu, paused or inactive stays in the game for as long as they like. A player whose reliable-packet queue fills up without ever acknowledging can still be dropped.
- **Smoother ships.** Other players' ships are drawn between two real updates, with nothing guessed, about 1.5 packet intervals behind (16.7 ms at 90 PPS; co-op timing uses 60 PPS). They won't glide through walls or closed doors, and a ship crossing a segment border no longer snaps ahead.
- **Same feel as D2.** D1's ship smoothing, including the second pass after physics, send pacing and robot handling now match D2's code. The old experimental switches `-interp`, `-rawships`, `-smoothships`, `-sendeveryframe`, `-ease` and `-demoraw` are gone.
- **Robots in co-op.** Robots controlled by another player move only by network updates, sent 20 times per second, with no local drift, wobble or added delay. Robot AI also behaves more consistently between players.
- **Short Packets always on.** Observers need it to link over SLikeNet, so there is no menu item, and a saved game profile can't turn it off.
- **Anti-cheat.** Only the original Descent data files (checked by PIG hash) are allowed online. Unsupported files stop you hosting or joining.
- **Crash fix.** Leaving a game and rejoining manually no longer crashes.
- **Version bump.** Multiplayer protocol 30006. Older builds can't join games from this version.
- **Rejoining Players Link Again**
A player who rejoins into a lower player slot gets a SLikeNet link to every player again, instead of staying on plain UDP with the higher-numbered ones.
- **Separate Game, Host And Join Ports**
-udp_gameport is the port the LAN game list searches on and Join Manually's game port, -udp_hostport is the port you host on, and -udp_myport is the port you join from. All default to 42424.
- **Join Manually Remembers Game Port**
A game port you type in Join Manually is saved and used again next time, including for the LAN game list.
- **Host Can Change Map**
The host can press Esc, pick Change Map, then a mission and starting level. Everyone goes straight to Prepare for Descent on the new map, with scores reset and the same game settings.
- **Menus Keep The Game Smooth**
In a multiplayer game the Esc menu and other screens no longer slow the game down, so the host keeps sending and relaying updates at full rate and observers see smooth movement.
- **Co-op Start Points**
In co-op every player starts on their own spot. Levels without co-op starts use their other player starts, so ships no longer stack on the first start.
- **No Plain UDP Fallback**
Ship positions and game messages only travel over SLikeNet. A player whose link to the host fails or drops is removed after 5 seconds. Joining, game lists and observers still use plain UDP.
- **Click To Join**
In Enter Game Address, a left click works like Enter.
- **SLikeNet Handshake Sound**
Your "SLikeNet Peer Link Success" line shows 2 seconds after a player appears and plays its own sound, slikenetmsg.wav. The chat line telling everyone else follows at 3 seconds with the same sound, and observer chat uses it too. No Player Chat Sound mutes it.
- **New Sound for SLikeNet Peer Link and Chat Message sends at 2 and 3 seconds**
Your "SLikeNet Peer Link Success" line plays slikenetmsg.wav 2 seconds after a player appears, and the chat line for everyone follows at 3 seconds with the same sound.
- **Link Failure Reason In The Log**
When a SLikeNet link fails, gamelog.txt gets one line with the real reason (no dial, no reply, no hello, full or no lane), the address and port dialled, your own port, whether you are host or joiner, and how many other players are linked.

## Running several copies on one PC

- **`proxy.cfg`.** Put a file named `proxy.cfg` next to the game with one line, `bind_ip=127.0.0.2`. That copy binds its game and broadcast sockets to that address instead of all addresses. An invalid address shows a red warning and falls back to all addresses.
- **One port for all.** Give each copy its own address (`127.0.0.2`, `127.0.0.3`, ...) and they can all use port 42424.
- **No background slowdown.** Windows 11 no longer slows down a game window sitting behind another one.
- **Link Failure Test Switch**
Start a copy with -slikenet_nolink and it refuses every SLikeNet link while still playing over plain UDP, so the other players see Link Failure with a reason. Failures can't happen between copies on one PC otherwise.

## Observers

Observing is its own part of the game. Observers have their own controls and camera, join over the same SLikeNet link as players (to the host only), see the host's chat and ping table, and can be recorded into demos.

- **Own controls.** Observers get their own custom controls.
- **Wall-aware camera.** The free-fly camera no longer passes through walls behind the ship.
- **Steady follow.** The camera follows the observed ship rigidly, with no ghosting or jitter.
- **Clean segment borders.** The first-person and free-view camera no longer jumps when crossing from one segment to the next.
- **Fading ships.** Ships that get close to the observer camera fade out so they don't block the view.
- **FPS counter.** The Graphics menu FPS Counter now works for observers and in observer demos.
- **Show Observer Messages.** A new Misc option, on by default, lets non-observers see or hide observer chat. The host relays observer chat to all players.
- **Observing host chat is blue too.** A host who is observing chats in the same all-blue style, name and text, and follows the same toggle.
- **Centered gun sounds.** Following a ship in first person, its guns sound centered, the same as your own.
- **Respawn sound in place.** The observed ship's respawn sound plays where it respawns, not from where it died.
- **Observer List Above FPS**
The OBSERVERS list and streaks sit above the FPS line in every view, live and in observer demo playback, instead of at the bottom right over the weapon rows.
- **Observer Ping**
Observers now get the host's ping table, so with F6 network stats and the kill list on, the kill list shows real pings instead of 0. In a normal game they are from the followed player's point of view; with Retro Protocol they are the host's ping to each player.
- **Observer Chat Message SLikeNet Message Sound Included in D1-SFX.DXA**
Observer chat plays the slikenetmsg.wav sound, which comes in D1-SFX.DXA as well as XTEXTURES.DXA.
- **Outline Through Walls (F4)**
Press F4 as an observer or in a demo to see every ship as a thin outline in its own colour, even behind walls, so you can follow a fight you cannot see. Press F4 again to switch it off.

## Demos

Demos were reworked: they are recorded and played at your own frame rate with the exact camera, so an observer demo plays back the way the match looked live. The new demo player (Arne's dem2) adds effects and sound in playback, view switching, free flight and a chase cam.

- **Recorded at your frame rate.** Demos store about one frame per rendered frame, set by your FPS cap (up to 360). They used to be fixed at 20 frames per second, which looked choppy on fast PCs. Higher rates make bigger files.
- **Played at your frame rate.** Playback runs in real time at whatever frame rate you are running, so speed is always correct, and blends between recorded frames.
- **Exact camera.** Demos store the camera's exact position and orientation, and ship smoothing runs while recording, so an observer demo plays back the way it looked live.
- **New demo format.** Demo version 14. Demos recorded by older builds no longer play.
- **Playback HUD.** `FPS` shows your live frame rate and `DEMO` shows the rate the demo was recorded at, so you can compare. The `DEMO` readout no longer jumps around during playback and, like `FPS`, updates once a second.
- **No seam at segment borders.** The playback view no longer pops when the camera crosses a segment.
- **Fixes.** The HUD no longer goes blank when fast-forwarding demos as an observer. Fast-forward and rewind steps scale with your FPS cap.
- **Bomb Count In Demos**
Prox bombs picked up or dropped while another secondary is selected now show in playback, rewind included. Older demos still play.
- **New Demo Player (Arne's dem2)**
Effects and sound play back with the demo, and you can switch views, fly free, use a chase cam and see the ghost status bar. Your own demo binds work, FOV stops at 110, and a demo holds at its end instead of closing. Several playback crashes are fixed.
- **Pickup Lines Left Out Of Demos**
New demos no longer save weapon pickup and weapon select messages, so another ship's view stops showing the recorder's pickups. Older demos still show them.
- **Flash And Lock Tone Only For The Player You Watch**
Screen flashes in a demo now show only when you watch a player in first person, and only that player's flashes. The homing lock tone plays only for the ship the camera is in.
- **Demo Restart And Jump To End**
Ctrl+Rewind restarts the demo and Ctrl+Fast Forward jumps to the end. Free flight keys always work, even while the demo is paused.

## HUD and options

- **Speedrun timers:** RTA covers gameplay and level transitions. IGT covers gameplay only and stays visible (frozen) over the pause screen. Loading a save or using cheats turns them white. Toggle them in the Misc menu. Timer issues are fixed.
- **"Suppress HUD Messages (SP)"** replaces "No redundant pickup messages". It hides all single-player HUD text except ammo/shield warnings.
- **HUD messages stay longer.** A single message shows for 4.5 seconds, and stacked messages 3 seconds each (up from 3 and 2). Repeats reset to 3 seconds.
- **Graphics toggles.** Turn custom graphics, textures and models on or off. The texture toggle now works correctly.
- **Flash toggle.** Reduced Flash is your own Graphics menu setting. Off is off everywhere. On in multiplayer also needs the host's Reduced Flash option.
- **Velocity meter.** New optional readout, toggled in the Misc menu. Velocity is recorded into demos whether or not the readout is shown.
- **Power-ups.** Fixed orientation and rotation for 3D models. Spin speeds are retuned and Quad Fire is tilted.
- **3D Prox Bomb**
A live proximity bomb now draws with when custom models are on.
- **Fixed HUD Rows**
Full screen keeps FPS, DEMO, RTA, IGT and velocity stacked above the weapon rows, so nothing overlaps and nothing moves when you switch HUD modes. Multiplayer and multiplayer demo playback use the same layout, and Alt HUD #1 now shows the bomb count.
- **Click Anywhere acts as Enter on Menus**
In menus and file or pilot lists, a left click on empty space picks the highlighted item, like Enter. Yes/No and other message boxes still need a click on a button.
- **Bounty Skips Observing Host**
A new bounty target is never the host who is observing, and a leaving player is never picked as the target that replaces them.
- **Vulcan Becomes Gauss**
A host option, and a Misc option for single player, that turns the Vulcan cannon into D2's Gauss: slower, harder-hitting shots with a tight spread and no splash, using Vulcan ammo. It comes with its own sound, HUD icon, pickup sprite and 3D model.
- **Gauss HUD, Textures And Sound**
The D1 Models-Textures pack now carries the Gauss art: the gauge21b HUD icon and 16-frame pickup sprite in XTEXTURES.DXA, the 3D pickup model in XPOWERUPS.DXA, and the gauss.wav firing sound, a new recording, in XHDSOUNDS.DXA. The Gauss art shows even with custom textures off.
- **960x540 Default Resolution**
Fresh installs now start at 960x540 (16:9) instead of the old 640x480, and so does the Default answer when the game asks about a too-big resolution at startup. Your saved resolution in descent.cfg is kept as it is.
- **Weapon Boxes Let A Custom HUD Show Through**
The weapon picture boxes no longer draw a black backing, so a custom 2D cockpit is seen behind them.

## Features

- **New Names: D1x-SLikeNet.exe And D1x-SLikeNet-GL.exe**
The download is now D1x-SLikeNetBinaries.zip. It holds D1x-SLikeNet.exe (was 1.1), which joins Redux games, and D1x-SLikeNet-GL.exe (was 1.2), the full OpenGL game. The window titles and main menu match.

- **Fullscreen, Borderless And Windowed Modes**
The Fullscreen and Borderless window boxes in Screen Resolution now give four real modes. Fullscreen alone is exclusive and keeps the mouse trapped. Fullscreen with Borderless covers your whole monitor and shows the game picture pixel for pixel in the middle, with black around it; a resolution bigger than the monitor is shrunk to fit. Borderless alone stays exactly where your window was, and a bordered window slides back on screen after a resolution change. Before, Borderless did nothing in fullscreen and a resized window could open half off the screen.
- **24-Bit PCX Menu Backgrounds**
Menu boxes, the main menu (menuh.pcx) and the level-end message screen now read 24-bit PCX files: millions of colours instead of 256. A 24-bit picture goes straight to the screen with no palette, so it can never change the colours of the menu text. That is what used to turn menu lettering the wrong colour after changing resolution or graphics settings. 8-bit PCX files still work and keep their own palette.
- **Safer Resolution Changes**
Going more than two sizes above your monitor in the list, or past 1.5 times its width or height, asks "Are you sure?" first: on a 1920x1080 screen the next two sizes up are fine and the third one asks. It then gives you 15 seconds to pick Keep before it switches back on its own. If the game is closed on one anyway, the next start opens at 960x540 and asks whether to go back to it, so nobody gets stuck on a screen they can't see.

- **D2 Sound Occlusion**
New switch in the Sound menu. On, closed doors and walls block sound like in D2, and D2's own sounds play at 44.1 kHz 16-bit from XHDSOUNDS.DXA, with new recordings of Laser 1, Fusion and Spreadfire levelled to match D2. Off is the original D1 sound, carrying through closed doors. Download XHDSOUNDS.DXA from the Models-n-Textures pack to hear the D2 sounds; without it the switch still changes the occlusion.
- **D2 Briefing Sounds**
Briefings now sound like D2's: a beep while the text types, and D2's hum under the briefing when no music is heard (music volume 0 or no music playing), two FX steps below your other sounds. Both sounds come in XHDSOUNDS.DXA from the Models-n-Textures pack.
- **Enhanced Explosions**
Explosions now throw sparks, embers and smoke, and the air above lava shimmers with heat. It is your own Graphics menu setting (Enhanced Explosions, on by default), not a host option, so each player chooses for themselves. It needs the OpenGL renderer.
- **Vivid Laser 3**
The stock laser 3 bolt is a pale blue that washed out to white. It is now drawn in a clear blue. This is only how the shot looks on your screen, so it is not a host option, and weapon_fx.cfg has a new optional "vivid" value if you want to tune it.
- **Chase Camera Cheat**
Type byebyemonkey in single player for a chase camera 15 units behind your ship. Rear view puts it in front looking back, and F3 still cycles cockpit, status bar and full screen HUD. It switches off while you are dead, in the end sequence and while recording a demo.
- **Engine Glow**
Each thruster glows twice: a round fireball that always faces you, and a flat disc fixed right behind the fan. Both are placed from the ship model, fade in and out smoothly, and brighten by speed in three stages: 40% at 58, 65% at 76 and full at 95. They are always on with custom models, whatever the particles option says, and off without custom models.
- **Steadier Frame Rate**
Vsync is off and the particle shaders are warmed up at start, so the first explosions in a fight no longer hitch.

## OpenGL

- **D1x-SLikeNet 1.1 Keeps Lighting Minimal**
One Enhanced Lighting box: on gives coloured per-pixel light, HDR, bloom and bump maps; off is the stock Redux look with no colour. Sparks, embers and engine glow stay on either way. Enhanced Turning, the FOV slider, shield bubbles, smoke and heat shimmer are not in this build.

- **D1x-SLikeNet 1.2 Has Full OpenGL Integration**
Shield bubbles, smoke trails, smoke explosions, heat shimmer, Enhanced Turning and the FOV slider, all with the full lighting.

What we did to the OpenGL renderer: the effects, shields, cockpit and light we added or reworked.

- **OpenGL Effects Update**
HDR, bloom, per-pixel dynamic light, glowing shots and explosions, and Enhanced Lighting Effects as a host option, plus a Reduced Shield Flash option. The stock weapon lights are built in, and weapon_fx.cfg tunes them.
- **Shield Bubbles**
Shields draw as a bubble the size of the ship's hit sphere, with ripples on confirmed hits and a spawn-in bubble.
- **3D Cockpit And VR**
DMAX's 3D cockpit (F3) and VR support, with `-vrlights` and `-vrglow` for the VR look.
- **Colored Particles**
Hit sparks and missile trails are colored. There are no muzzle sparks, no smoke blobs and no cut-out edges, and `-noblastsmoke` turns the blast smoke off. Enable Particle Effects is a netgame option.
- **Lighting Switches**
New command-line switches to tune the lighting: `-offlight`, `-enhlight`, `-enhshot`, `-offreach`, `-offblast`, `-shipradius`, `-shiplight` and `-softfade`.
- **3D Cockpit Effects**
The 3D cockpit has scene lighting, an invulnerability glow, a see-through cloak and a cloaked cockpit view.
- **Sprites And Depth**
Sprites no longer fade into walls, and the SSAO effect was removed.
- **Blue Laser Matches The Others**
The level 3 laser now uses the same glow and whiteness recipe as the purple and green lasers, with a little more glow, so blue no longer looks flat next to them.

## Options

- **Screen Resolution Aspect Filter**
"use custom values" is now a checkbox. Type an aspect such as 16x9, or step through 4x3, 5x4, 16x10, 16x9 and 21x9 with the arrow keys, press Enter, and the list shows only that shape. Typing a width fills in the height for that shape (555 becomes 555x312), typing past the x fills in the width, and with 0x0 the aspect follows whatever you type. The last 2 custom resolutions you applied stay in the list until you untick the box, and it is all saved in descent.cfg.
- **More Resolutions In The List**
960x540 and 854x480 (16:9) and the 16:10 sizes 1024x640, 1152x720, 1280x800, 1440x900 and 1680x1050 are now in the Screen Resolution list, so they are easy to pick. The list is sorted by size, biggest first, like your monitor's own list.
- **Resolution Box Works Like A Text Box**
The resolution box has a normal cursor: Left and Right move it, Home and End jump to either end, Backspace deletes before the cursor and Delete after it. Right at the end steps to the next bigger resolution of the current shape, and Left at the start to the next smaller one.
- **Enter On Fullscreen And Borderless**
Space ticks the boxes as before. Enter on a ticked box applies the window mode straight away, Enter on an empty box does nothing, and a quick double Enter ticks it and applies it.
- **FOV Up To 110 In Multiplayer**
The FOV slider (90-120) is client side. In single player and co-op it goes all the way to 120. In every other multiplayer mode it stops at 110, so nobody sees much wider than the rest. Opening the menu in a multiplayer game does not change your saved FOV, so your wider single-player setting comes back afterwards.
- **Enhanced Lighting Off Keeps A Grey Light**
With Enhanced Lighting Effects unticked, shots and explosions still light the walls with the game's own grey light, with just a faint tint of their colour: light blue lasers, orange-yellow vulcan and explosions, bluish spreadfire and homers, green smart missiles and a yellow flare. Bloom and the other extra effects are off. The host's Enhanced Lighting Effects switch is a permission: when the host turns it off, everyone gets this grey light, and when it is on, each player's own setting decides. Outside a netgame you keep your own setting.
- **Bright Ships In Single Player**
Your own ship is always drawn bright, as Bright Player Ships does in a netgame. You see it with the chase camera.
- **Ultra Wide FOV (-uw)**
Add -uw to the ini, or name the exe ending in uw.exe, and FOV 90 keeps the stock vertical view at any screen width. On a 5120x1440 screen you see what Redux shows, with more at the sides. Off by default, and it changes nothing at 16:9.

## Menu Options

- **Gauss Replaces Vulcan in D1 Host Option (no changes made to game files)**
The host can tick "Vulcan Becomes Gauss" so the Vulcan cannon plays as D2's Gauss for everyone. The original game data is not changed.
- **Toggle Vulcan To Gauss Option**
Misc options has "Vulcan Becomes Gauss (SP)" for single player, so you don't need a host to try it. Why, you might ask? Because Gauss!
- **Netgame Options Regrouped**
The advanced netgame options are regrouped, and items hide and show with their switch. New: Retro Protocol is always on, Limit Duplicate Proxy Spawning, Reduced Gauss Splash (12.5 a hit), Enable Particle Effects, and custom models and textures as separate switches.
- **Allow Enhanced Turning**
A host option with a Max Turn Limit.
- **Change Map In Single Player**
Change Map is no longer host-only: it also works in a single-player game.

## DXA Graphics

- **New Door Textures**
Doors 08, 12 and 28 now have clean supertransparent openings with no blended pixels on the edges. Download the new Models-n-Textures pack (XTEXTURES.DXA) to see them.

- **New HD Menu Box Pictures In D1-GFX.DXA**
Five new stone pictures, one per box shape: scoresb-tall (648x720), scoresb-square (900x720), scoresb-std (1152x720), scoresb-wide (1440x720) and scoresb-strip (2160x720). Each menu box picks the one closest to its shape and fits it corner to corner, so the bevel shows on all four sides instead of the picture being zoomed into its top-left corner. Download the new D1-GFX.DXA from the Models-n-Textures pack to get them; without it the boxes use the plain scoresb.pcx.
- **New Gauss Image for HUD and Cockpit in XTEXTURES.DXA**
The Gauss weapon picture for the HUD and cockpit is gauge21b.png in XTEXTURES.DXA.
- **New Pyro Model in ZMODEL2.DXA**
The Pyro ship has a new model, in the new ZMODEL2.DXA.
- **Fresh Texture Packs**
XTEXTURES is rebuilt from the loose XTexturesD1 folder. XMODEL has darker engine fans, and the second pyro ship is now XGxMODEL.
- **Muzzle Flash Fade**
The red muzzle flash textures fade smoothly now instead of showing hard red blobs or a black outline over ships.
- **Second Pyro Tips**
The gun tips of the second pyro are now dark grey, no longer flat black.

## BugFixes

- **Demo Black Bar Gone**
Watching a recorded rear view without a cockpit no longer leaves a black bar across the screen.

- **Observer Options Tick With Enter**
Enter ticks the checkboxes in the observer options menu, and leaving the menu saves them to your profile.

- **RTA And IGT Start Fresh**
Both timers reset when you leave a game.

- **Spawn Bubble Plays Once In Demos**
A demo no longer replays the spawn-in bubble when a ship gets a new object number.

- **Bright Ships And Missiles In Demos**
Ships and missiles are drawn bright in single player and demos, as in Bright Ships net games.

- **Steady Frame Rate in 1.1**
The 1.1 build no longer writes a log line every frame in net games, so FPS holds steady.

- **No ship flash before respawn.** A dead player's ship no longer shows briefly at the spot they died just before they spawn.
- **No stray shots from the death spot.** Pressing fire to respawn no longer makes a shot appear where you died.
- **No flares while dead.** With Preview spawn, a dead player can no longer launch a flare from where they died.
- **Position updates go out sooner.** Ship positions are sent right away instead of waiting up to 10 ms. Positions stuck in the send queue for over 100 ms are dropped instead of arriving late in a burst.
- **Network clock fix.** The network clock no longer loses up to one frame every 65 seconds.
- **Quieter `-debug` console.** The per-packet `Packet OUT` and `Packet IN` lines are off. The traffic summary lines stay.
- **Velocity meter clear of FPS.** In the death camera's letterbox view the velocity meter sits in the bottom bar instead of on top of the FPS line.
- **HUD modes in demos.** Alt+F7 now cycles the HUD modes during demo playback too, and the demo F1 screen lists it.
- **Cruise survives respawn.** Die with cruise control on and you respawn with it still on, at the same speed.
- **Last Input Wins.** New Controls option under Sticky Rearview, off by default. With both opposite slide or bank directions held, the one pressed last moves the ship instead of the two cancelling out.
- **`frametime` toggles the FPS counter.** Type it in game or during demo playback. It is not a cheat: no cheat flag, and your score is kept.
- **Shield orb tilt.** The 3D shield orb now spins at a 44-degree tilt.
- **JinX Mode Options Keep Toggles**
Toggles changed with in Observer Options save with Esc.
- **Autoselect Once Switches When Dry**
With Autoselect only once on, picking up a missile while sitting on prox bombs with no missiles left switches to it again.
- **Cheat Codes Work Again**
Typed single-player cheat codes work again. The frametime check was eating every typed letter before the cheat check saw it.
- **Bad Packets Can't Corrupt Memory**
Network messages with an impossible player number are ignored instead of writing outside the game's player lists.
- **Failed Joins Clear Themselves**
A player who starts joining but never arrives (wrong level file, crash, closed game) is removed for everyone after 20 seconds, so they don't stay listed and the next player can join.
- **No Crash On Exit**
Closing the game no longer crashes in OpenGL, so the last gamelog lines are kept.
- **Right Names In The Memlog**
Closing the game window after leaving no longer writes a second memlog with your own name in place of the host's.
- **Robot Messages Checked**
Robot messages with an impossible robot type, gun or segment are ignored, an update for an unknown robot no longer moves a different one, and a full object list no longer breaks robot respawns.
- **Boss Death Roll For Everyone**
The boss spins, explodes and starts the countdown on every screen, observers included, not only for the player who controlled it.
- **No Crash On Rejoin**
Leaving a game and rejoining right away no longer crashes while the game waits for the host's settings.
- **Observer Stays Listed**
An observer stays on the HUD list, shown once, across map changes, gets every packet once, and can rejoin without "game is full".
- **Robot Drops Land Together**
Items a robot drops start out the same on every screen, so they land in the same place for everyone.
- **Observer Ignores Blasts**
Explosions no longer push or damage the observer's camera.
- **No Weapon Crash After Loading**
Loading a co-op save no longer crashes with "Secondary Weapon is not in order list". Everyone keeps the weapons they had selected.
- **Crashed Players Removed**
A player whose game crashed or was closed is removed for everyone about 10 to 15 seconds later, so observers can't watch them and their slot frees up.
- **Backing Out Of A Join**
A player who backs out of the waiting box while joining is taken out at once, so nobody keeps sending to them.
- **Observers See Joins**
Observers now see players who join or rejoin while they watch, and a game that switches from observing to playing no longer stays on the observer list.
- **Bounty Mode Endless Loop**
Picking a new bounty target can no longer hang the game when there is no player left to pick.
- **Game Stops Grabbing The Mouse**
In windowed and borderless modes, clicking off the game or alt-tabbing now lets the mouse go straight away, and the game only takes it back when you click on it. It no longer pulls the cursor back while you use another window or monitor, and hovering over the game doesn't turn your ship. "Keep Keyboard/Mouse focus" only holds the cursor while you are playing, never in menus or after Esc.
- **Enter In Screen Resolution Keeps You In The Menu**
Pressing Enter on a resolution used to change it and throw you out of the menu straight away. Now the menu stays open: Enter ticks a resolution, and only Enter on the one already ticked changes it.
- **Mouse Clicks On Resolutions**
Clicking a resolution ticks it without changing your screen, and clicking the ticked one again applies it, so a stray click can't switch resolutions on you.
- **Screen Sharing Fullscreen Borderless**
Discord and OBS screen capture no longer freeze on one frame in Fullscreen Borderless. Windows took the monitor-sized window for real fullscreen and skipped the desktop that capture reads from, so the window is now one pixel taller than the screen.
- **Mouse Matches D1x-Redux**
The mouse is read the same way as in D1x-Redux, so aiming and turning feel exactly as before. Nothing about mouse input, movement or physics was changed in this release.
- **Enhanced Lighting Setting Sticks**
Unticking Enhanced Lighting Effects in the Graphics menu now saves, so it stays off the next time you open the game. In multiplayer the host's Enhanced Lighting switch still decides for everyone.
- **One Screenshot Per Print Screen**
Pressing Print Screen takes one screenshot, even when Windows (the Snipping Tool) swallows the key release, which used to make it repeat on and on.
- **No Crash On Proximity Bomb Pickup**
Picking up proximity bombs while another weapon is selected no longer crashes the game while a demo is recording.
- **Demo Sound Follows The Ship You Watch**
In a recorded demo, sounds now come from the ship you are watching, not from the player who recorded it. Shots, hits, pickups, refuelling and the homing beep all move with the view when you switch players. Demos recorded before this keep their old sound.
- **Glows And Sparks Not Cut By Doors**
Hit glows and sparks near a door frame, grate or fan are no longer sliced off with a straight edge, and shots in front of a door are no longer painted over by it.
- **Demos No Longer Freeze When A Player Dies**
A demo that reached a player's death could freeze, or crash the game, at that moment. It now plays on through the death.
- **Doors Open On Screen In Demos**
In a recorded demo, doors now open and close on screen. Before, the door sound played but the door stayed drawn shut.
- **Right Names On Demo Player Cards**
The player cards at the top of a watched demo show each player's own name. Some demos showed the same name on every card.
- **Every Ship Textured In Demos**
In a recorded demo, every player's ship now shows its own colors and textures. Before, one ship could be drawn flat blue.
- **Print Screen Takes A Screenshot Again**
Print Screen is no longer ignored. It takes the game's own screenshot once per press, as it originally did.
- **Hits Land On The Hull**
Sparks and explosions from confirmed hits now appear on the real ship hull instead of the invisible bubble around it. The hitbox did not change.
- **Hits Confirmed By The Victim Flash Through Walls**
A hit the victim confirmed with a clang now flashes through walls for observers and demo viewers. Shots that only touch the bubble show nothing.

## For testers

- Console traffic. Orange `[TX]` and blue `[RX]` lines, a 5-second summary and a PData line. The log ends with lane and channel totals.

---

## Developer Notes

### Ports

- Gameplay uses one port. SLikeNet opens the socket on the game port (42424 by default) and the game's plain UDP shares it (`main/net_udp_socket.c`, `udp_open_socket`). SLikeNet's receive thread claims its own traffic and queues the game's plain datagrams for the game (`main/slikenet_bridge.cpp`).
- Other sockets: the tracker uses its own port (socket 2). Socket 1 opens only for a custom port, to keep 42424 open for LAN broadcast discovery.
- No plain-UDP fallback. If SLikeNet can't bind, it retries 10 times at 50 ms intervals, then host or join fails. Per-peer fallback remains: until a peer finishes the SLikeNet handshake, its packets go out as plain UDP on the same socket.
- The earlier "game port + 1000" lane was removed in commit `ba084aab`.

### Lane lifecycle (leave and rejoin)

- Every open path (host start, manual join, game list) goes through `udp_open_socket`, which closes the old socket first. That calls `slikenet_shutdown()`, and `slikenet_startup()` shuts down again before starting, so a stale lane cannot survive a reopen.
- Closing happens on a clean leave (`multi_leave_game` → `net_udp_leave_game` → `net_udp_close`), on cancelling a join or host setup screen, and on a failed wait for sync.
- Leaving waits at most 100 ms (`peer->Shutdown(100)`). The last test showed the host dropping the player in the same second.
- The no-packet timeout is disabled: `net_udp_timeout_check` returns early (`main/net_udp.c`), so the 15 s `UDP_TIMEOUT` no longer drops anyone. A player who vanishes without leaving (crash, unplugged) keeps their slot until the host ends the game. The 15 s unacknowledged-packet drop in `net_udp_noloss_process_queue` (players and observers) is commented out too: the packet is just discarded from the queue. One path remains: a full reliable-packet queue still dumps a player who never acknowledges, and a client then leaves with a "failed sending important packets (queue full)" message.
- Weak spot: if the port stays busy through all 10 retries, host start and join return silently. Only the console shows "NOT STARTED". Worth adding a message box.
- Not traced: being kicked, a host crash, and the end-of-level path.

### proxy.cfg

- One line, `bind_ip=<ipv4>`, in the working directory. It makes that copy bind its game and broadcast sockets to that one local address. The tracker socket is not affected. An invalid IP prints a red warning and falls back to all addresses.
- Not the same as the game's relay feature (`UPID_PROXY`, `CONNT_PROXY`), which sends packets through the host when two players can't reach each other directly. That code is untouched.

### Why SLikeNet is better than the old code

Design improvements read from the code, not measurements. The one local test lost 2 of about 2400 packets, which says nothing about the internet.

- Sequenced positions. A late or out-of-order position packet is dropped and the newest wins.
- Real delivery modes. Reliable packets are tracked by SLikeNet, with the game's ACK layer still on top. Non-critical ones stay unreliable. The ACK sequence is now 32-bit, so long games don't wrap it.
- Handshake. Connections are established by a token-checked hello, with a connect state per peer.
- NAT. Joiners dial out to lower-numbered players and the host. The bridge remembers each peer's real address even if NAT changes it.
- One socket. One port to forward, and no second port to collide with.
- Diagnostics. Per-lane totals and a PData rate line in the log and `memlog.txt`.

### How robot smoothing works

Code: `main/multibot.c`, lines 673-862.

**Old behavior.** Each robot-position packet nudged the robot toward the new pose and also fed an invented velocity into the physics. That overshot, the next packet pulled it back, and the robot vibrated.

**New behavior, per frame** (`multi_interp_update_robots`, after the network is read):

1. **Record.** `robot_interp_push` stores position, orientation and local arrival time for the last 4 poses of each robot, plus a smoothed gap between that robot's poses (3/4 old, 1/4 new).
2. **Zero velocity.** On every pose packet the robot's velocity is set to 0, so physics never moves a remote robot between packets.
3. **Delay.** Draw time is "now minus delay". Delay is 1.25x the robot's own pose interval, clamped to 62-125 ms. The default interval is 50 ms.
4. **Blend.** Find the two received poses on either side of the draw time. Position is a straight line between them. The facing and right vectors are blended and re-normalized.
5. **No extrapolation.** If the draw time is past the newest pose, the robot is held there.

**Limits:**

- No new pose for 0.75 s: the robot is left alone.
- Silence over 1 s, time going backwards, or a jump over 80 units (teleport or reused object slot): history restarts.
- Skipped: exploding robots and robots you own. Two poses read in one frame keep only the newer.

**Cost:** other players' robots show about 60-125 ms behind their real position. Same idea as the ship interpolation.

## Changelog

Everything since the clean baseline (tag `D1-SlikeNet-clean-baseline`, 2026-10-10). The full technical list for the repo.

### Multiplayer and networking

- SLikeNet carries in-game traffic (ship positions, combat actions) on the game port, alongside plain UDP. Both share one socket on port 42424 by default (`main/slikenet_bridge.cpp`, `main/net_udp_socket.c`).
- Datagram filter on the receive thread: SLikeNet takes its own packets and queues the game's plain datagrams (128 slots) for the game.
- Delivery modes: positions sequenced, object data reliable ordered, other game data unreliable or reliable as before. ACK sequence is 32-bit.
- Token-checked hello handshake. Joiners dial lower-numbered players and the host; observers dial the host only. Per-peer fallback to plain UDP until a peer finishes the handshake.
- No plain-UDP fallback if the lane cannot bind: 10 retries at 50 ms, then host or join fails.
- Packets Per Second (10-90) holds its target when frames run late. Frame rates up to 360 FPS.
- Anti-cheat: only original Descent data files (checked by PIG hash) are allowed online.
- Short Packets is always on, because observers need it to link over SLikeNet. There is no menu item, and a saved game profile can't turn it off.
- HUD link status at match start: "SLikeNet Peer Link Success" or "SLikeNet Peer Link Failure" per player.
- Handshake diagnostics in the console: `SLikeNet Handshake OUT` on each connect attempt, `SLikeNet Handshake IN` every 5 s while handshakes arrive. Lane totals added to `memlog.txt`.
- The 15 s no-packet player timeout is disabled (`net_udp_timeout_check` returns early). The 15 s unacknowledged-packet kick in `net_udp_noloss_process_queue` is commented out for players and observers. A full reliable-packet queue still dumps a non-acknowledging player.
- Fixed a crash when leaving a game and rejoining manually.
- Multiplayer protocol 30008; older builds cannot join.
- Removed the earlier "game port + 1000" lane.

### Running several copies on one PC

- `proxy.cfg` with `bind_ip=<ipv4>` binds that copy's game and broadcast sockets to one local address, so several copies can share port 42424.
- Windows 11 EcoQoS opt-out (`arch/sdl/timer.c`): a window behind another one is no longer slowed down.

### Ships and robots

- Remote ships are drawn between two real updates with no extrapolation, about 1.5 packet intervals behind (16.7 ms at 90 PPS; co-op timing uses 60 PPS), and cannot pass through walls or closed doors. The smoothing runs again after physics each frame, and a ship crossing a segment border no longer snaps ahead.
- D1's ship smoothing, send pacing and robot handling now match D2's code. Removed the experimental switches `-interp`, `-rawships`, `-smoothships`, `-sendeveryframe`, `-ease` and `-demoraw`.
- Co-op robots controlled by another player move only by network updates, sent 20 times per second, with no local drift, wobble or added delay. Robot AI behaves more consistently between players.

### Observers

- Own custom controls.
- Wall-aware free-fly camera.
- Rigid third-person follow, no ghosting or jitter.
- First-person and free-view camera no longer jumps at segment borders.
- Graphics menu FPS Counter works for observers and in observer demos.
- Ships close to the observer camera fade out.
- Added Misc option "Show Observer Messages", a toggle for non-observers, under "No Player Chat Sound" (default on, saved as `showobsmessages`). The host relays observer chat to all players (`forward_obs_chat_to_players` in `main/net_udp.c`). No protocol change.
- Chat from a host that is observing shows all blue (name and text), the same blue as observer chat, and follows the same toggle.

### Demos

- Recorded at your frame rate (up to 360 FPS) instead of a fixed 20 FPS. Played back in real time at your frame rate, blending between recorded frames.
- Demos store the camera's exact position and orientation, and ship smoothing runs while recording, so an observer demo plays back the way it looked live.
- Demo version 14. Demos recorded by older builds no longer play.
- No seam when the playback camera crosses a segment.
- Playback HUD shows live `FPS` and the recorded `DEMO` rate. The `DEMO` readout no longer jumps around.
- HUD no longer blanks when fast-forwarding as an observer. Fast-forward and rewind steps scale with the FPS cap.
- Removed a leftover `ND FF: cockpit` debug line.

### HUD and options

- HUD messages stay 1.5x longer: single message 4.5 s (was 3 s), stacked 3 s each (was 2 s), repeats reset to 3 s (`main/hud.c`).
- Speedrun timers RTA and IGT, toggled in the Misc menu. Timer issues fixed.
- "Suppress HUD Messages (SP)" replaces "No redundant pickup messages".
- Graphics toggles for custom graphics, textures and models; the texture toggle works.
- Reduced Flash is your own Graphics menu setting. Off is off everywhere; on in multiplayer also needs the host's Reduced Flash option.
- Optional velocity meter in the Misc menu. Velocity is recorded into demos whether or not the readout is shown.
- Power-ups: fixed 3D model orientation and rotation, retuned spin speeds, tilted Quad Fire.
- Console traffic lines: orange `[TX]`, blue `[RX]`, 5-second summary, PData line.

### Build and repository

- Release build with `-O3`; SLikeNet linked with `--whole-archive`.
- Removed stray root files (`_renum.ps1`, `.clinerules`, empty `new/`) and the workspace `skills/` copies; Ponytail and caveman now come from user-level plugins.
- Fixed a `const` warning in `multibot.c`.

### BugFixes

- Ship interpolation history no longer stores samples while a player is a ghost, so a respawning ship isn't drawn or fired from its death position (`multi_interp_push_position`, `main/multi.c`).
- A fire packet that arrives while the sender is still a ghost revives the ship but drops that shot (`multi_do_fire`, `main/multi.c`).
- `allowed_to_fire_flare` refuses while the player is dead, closing the Preview spawn path (`main/game.c`).
- SLikeNet positions use `IMMEDIATE_PRIORITY`, so they don't wait for the thread's 10 ms tick (`main/slikenet_bridge.cpp`).
- SLikeNet unreliable timeout lowered from 1000 ms to 100 ms (`SLIKENET_UNRELIABLE_TIMEOUT_MS`).
- `timer_update` no longer overflows 32 bits every 65.5 s (`arch/sdl/timer.c`).
- `Packet OUT` / `Packet IN` console lines commented out; counters and summary lines unchanged (`main/net_udp_socket.c`).
