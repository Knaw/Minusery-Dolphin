Brawl Minus Dolphin 5.1.5-1 for Mac, with the Minus Hax tab and replays
Needs macOS 11 or later. Works on Intel and Apple silicon.

1. Copy these from the Windows version into this folder, next to the app:
     User             (the whole folder, with Wii/sd.raw in it)
     Match Settings   (optional: your rules and items)
   Keep portable.txt where it is. It tells the app to use that User folder.

2. Open "Dolphin Minus Hax.app". macOS will say that it can't check the app,
   because it isn't registered with Apple. Then either:
     - go to System Settings > Privacy & Security, scroll down and choose
       "Open Anyway", or
     - open Terminal, type   xattr -cr   and a space, drag this folder into
       the Terminal window and press Return. Then open the app again.

3. Folders from Windows that start with C:\ don't exist on a Mac. In Settings >
   Paths, set the default ISO and the game folders again, and in Settings > Wii,
   check the SD card path and the SD sync folder.
   In Settings > Graphics, choose Metal if a Windows backend was selected.
   Set up your controller again too.

4. Open Settings > Minus Hax and press "Compile and Package GCT" once, so that
   our codes are on the SD card. The app has everything it needs for that, no
   .asm files have to be copied.
   Do this again after you change something there, such as "Follow the save file"
   on the Unlocks page.

Brawl Minus starts with a black screen and without sound until the character
select screen is ready. That's the fast start, which skips the opening screen.

Every match is recorded. Tools > Brawl Minus Replays plays them again and lists
the best moments of each one, with famous combos such as the Ken Combo by name.
New replays store the exact moves and who hit whom, so that this also works with
three or four fighters.
During a replay, the players' controllers are shown over the game. "Show Inputs"
in the same window turns them off.

If a game misbehaves on Apple silicon: select the app, choose File > Get Info,
turn on "Open using Rosetta", and try again.
