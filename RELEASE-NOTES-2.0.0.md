## RexLiveless Guide, Profiles, and Social

- Added the ability to see friend requests **you sent** and cancel them.
- Added a **Messages From** preference: **Everyone** (default) or **Friends Only**.
- New gamertags containing slurs or profanity are now refused. An offensive existing gamertag shows as **Blocked Name**, and that player keeps their rank and score.
- Added **WASD** navigation to the Guide.
- **Sign Out** now sits above **Quit Game**, and both ask you to confirm.
- Removed custom gamerpic uploads, and the **Account Management** and **System Settings** menus.
- Fixed a slow sign-in bringing back an account you had signed out of.
- Fixed friends, messages, invites, lobbies, cosmetics, gamerpics, and themes from one account carrying over to another.
- Fixed refused actions looking successful, and added safer handling of bad or oversized server replies.
- Fixed garbled symbols and accented letters on the on-screen keyboard, and long or accented names being cut off incorrectly.
- Fixed the theme gallery using too much memory and not retrying pictures that failed to load.

## Progression and Leaderboards

- Added **Total Time Played** and **XP Source** to the Guide.
- Leaderboards now rank by most wins, then fewest losses. **My Score** puts you first with your real rank.
- Fixed card and match stats resetting after each match instead of adding up.
- Fixed some leaderboard rows missing the player's gamerpic.
- Fixed XP and playtime from several devices being counted twice.
- Fixed challenge rewards going to the wrong account after switching.

## Menus, Gameplay, and Controls

- Added **Card Counter**, off by default, showing your hand size at the bottom right of your hand.
- Added **Wii Remote and Nunchuk** support with pointer calibration, **GameCube and WaveBird** adapter support, **Steam trackpad** mouse options, a **PS4/PS5 light bar** that follows the selected card, and a controller vibration setting.
- Added a **Keyboard & Mouse Controls** page to **How to Play**.
- Signed-out players now appear as **User** with a UNO gamerpic, and the main menu reads **Active Matches: Not Signed In**.
- The clock now follows your system's 12-hour or 24-hour setting.
- The ticker's UNO facts are now curated history, and **Happy Holidays!** runs from Thanksgiving to December 25.
- Removed the render resolution, HDR, anti-aliasing, and VSync settings. VSync is always on.
- Fixed the sound and music sliders not responding to clicking and dragging.
- Fixed **Escape** not going back from **Player Stats**, **How to Play**, **Credits**, and **About**.
- Fixed custom music freezing the Guide while it loaded.

## VR, Streaming, and Discord

- Added **VR Virtual Screen** for OpenXR headsets on Windows and Linux, and **Open UNO in VR** on compatible Android headsets, with controller, hand pinch, or eye gaze input where the headset supports it.
- Added **Discord Rich Presence**, showing your menu, lobby, match, and round.
- Added **Streamer Mode** to hide private notifications and lobby details.
- Added an **OBS overlay** on Windows and Linux that shows public match information only.

## Windows, Linux, and Steam Deck

- Moved to **ReXGlue SDK 0.16** on all platforms.
- Added a **DirectX 12 or Vulkan** renderer choice on Windows.
- Added **Repair UNO.cmd** and **Start UNO.sh repair**, which fix a damaged install and keep your data.
- Added **Get the Update** when online play needs a newer version, and one-button **Update and Restart** on standalone Windows.
- Fixed the **Code 6 / linker** setup error on Windows. Build tools are now checked before compiling.
- Fixed setup failing with accented characters in Windows paths, or spaces and accents in Linux tool paths.
- Fixed the Linux build not starting after your original game files had moved.
- Faster compiling.

## Android Phones and 64-Bit Android TV

- Added **RecompLauncher Cloud Saves** support, music playlist folder import, and a **Loading UNO...** screen.
- Larger on-screen information, compact Guide and Pause buttons in matches, larger House Rules arrows, and drag-to-scroll leaderboards.
- **Return to Arcade** now closes the app.
- Better fit around camera cutouts and rounded corners.
- Setup now frees its memory once the game is running.
- Fixed duplicate tabs covering the leaderboard filter.
- Fixed some devices being reported as lacking Vulkan, and setup hanging while signing when memory was low.

## Before You Update

- Cloud saves now sync only player data. Device settings stay on each device.
- To restore a 1.6.3 cloud backup, restore it on **desktop** UNO 2.0 first, start and close the game, then make a new backup before restoring on Android.
