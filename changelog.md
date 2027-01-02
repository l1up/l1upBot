# 3.0.1
* New look for the bot's menus
* The "Update available!" text is bigger and shiny, so you can't miss it
* Updated about.md and README.md because they were unc

# 3.0.0
## Rendering
* **Renders are a lot faster**, and no longer stuck at the speed of the level
* **Video and audio are recorded together**, so the level doesn't play a second time for the sound (Windows)
* Pick your graphics card (NVIDIA, AMD or Intel) with a button for even faster renders, no more typing codecs (Windows)
* NVIDIA cards work on Linux / Proton too, if ffmpeg is installed on your system
* The bot asks before starting or stopping a render
* If something goes wrong, the render stops right away and tells you why
* The window no longer changes size when you start a render
* Fixed the end screen showing up for a moment with "Hide endscreen" on
* Fixed render presets forgetting the file extension
* Android on 2.2091 can't render yet, the FFmpeg API mod it needs isn't out for that version

## Everything else
* Added a floating button that opens the menu from anywhere (on by default on Android). You can drag it around, and turn it off in the settings
* The bot's menus and the trajectory are lighter on your game
* Fixed the seed not being saved in macros
* Fixed the speed showing 1 when no macro was loaded
* Fixed a possible crash when loading or deleting a macro
* + lots of cleanup and smaller fixes

# 2.5.0
* Fixed Frame Stepper input delay in specific cases
* Added warning icon when enabling cheats
* Added update checker
* Fixed dumbass show trajectory messing with physics cause why
* Fixed FFmpeg bugs
* Fixed audio not recording on render
* + other fixes

# 2.4.0
* Added Frame Stepper
* Added editor macro play

# 2.3.0
## Show Trajectory:
* now follows pads, orbs (hold line only) and game-mode portals
* Player 1 / Player 2 can be turned on or off separately, and so can pads, orbs and portals
* much cheaper to draw, and it no longer draws once you have died

# 2.2.0
* Reduced saved macro sizes
* Builds for GD 2.2081 as well as 2.2091

# 2.1.0
* 2.2091 Release
* Android macro breaking fix!!

# 2.0.0
* Added perfect startpos switcher compatibility.
* + Others.

# 1.0.0
* Perfected vanilla macro accuracy.
* + Others.
