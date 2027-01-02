TRACKER CYCLES FOR WINDOWS
==========================

Write Tracker Cycles code on a PC, open and save Tracker projects, turn Tidal
songs into projects, and show a Tracker's code on a projector. Windows 10
(version 1903) or 11, 64-bit. Nothing to install, and no WSL.

The app makes no sound of its own: it plays through SuperCollider and SuperDirt,
which are free. Without them everything else works. See "Sound" below.


START
-----
1. Right-click the .zip you downloaded, Properties, tick "Unblock" if it is
   there, OK. Then right-click it again and choose "Extract All".
   (Don't run the app from inside the .zip: it needs the files beside it.)
2. Open the TrackerCycles folder and double-click TrackerCycles.exe.

If Windows says "Windows protected your PC", that is because the app isn't
signed: click "More info", then "Run anyway". It asks once.

If it says that Smart App Control blocked the app, there is no "Run anyway":
Windows 11 then only lets known or signed apps run. The only way is to turn it
off for the whole PC, in Windows Security > App & browser control > Smart App
Control. That is a real loss of protection, so decide if you want it.

You start in "work.tidal", in Documents\Tracker Cycles. To open something else,
drag it onto TrackerCycles.exe:
  - a Tracker project's folder, on the card or a copy
  - a .tidal file

Ctrl+Enter plays the block you are in    Ctrl+S      saves
Shift+Alt  silence                       Ctrl+Space  what fits here
Ctrl+N     open a Tidal song as a new project
Ctrl+I     add a Tidal song to this project (Space marks several, in order)
Ctrl+Shift+N   a new empty project, to add songs to
Ctrl+Shift+E   projector, Spout and OSC  Ctrl+Q      quits

"Tracker on USB.cmd" shows the code of a Tracker on a USB cable, for a
projector or visuals. The Tracker needs Tracker Cycles 1.2.


SOUND: SUPERCOLLIDER AND SUPERDIRT (once, about 20 minutes)
-----------------------------------------------------------
1. SuperCollider. Get the Windows installer from
       https://supercollider.github.io/downloads
   (3.14.1 when this was written) and install it with the normal choices.

2. Git. SuperCollider fetches SuperDirt with it. Get it from
       https://git-scm.com/download/win
   and install it with the normal choices. If SuperCollider was open, close it
   and open it again, or it won't find Git.

3. SuperDirt. In this app's SuperCollider folder, double-click
   "1 install SuperDirt.scd". (If Windows asks what to open it with: SuperCollider,
   scide.exe.) Click in the last line and press Ctrl+Enter. It also fetches the
   standard samples, so it takes a few minutes. It is done when the "Welcome to
   SuperCollider" text comes a second time in the Post window.

4. Only for SuperDirt's synths (superpiano, supersaw ...), not for samples:
   get sc3-plugins for Windows from
       https://supercollider.github.io/sc3-plugins
   In SuperCollider run   Platform.userExtensionDir   (Ctrl+Enter). It shows a
   folder: make it if it isn't there, and put the SC3plugins folder in it.
   Then Language > Recompile Class Library.


EACH TIME YOU PLAY
------------------
1. Open "2 start SuperDirt.scd" in SuperCollider, click in the code and press
   Ctrl+Enter. Wait for "SuperDirt: listening". If Windows Firewall asks,
   either answer works: the sound stays inside this PC.
2. Start TrackerCycles.exe and press Ctrl+Enter on a block.

A project's own instruments are loaded into SuperCollider by themselves. The
very first time, start the app once before step 1.

To have SuperDirt start with SuperCollider: File > Open startup file, paste all
of "2 start SuperDirt.scd" into it, save.


NO SOUND?
---------
- "Class not found: SuperDirt": step 3 didn't finish. Check that Git is
  there (type   git --version   in a Command Prompt), restart SuperCollider and
  do step 3 again.
- "Could not bind to UDP port 57120" or the server won't start: an old
  SuperCollider is still running. End sclang.exe and scsynth.exe in Task Manager.
- The server stops with a sample rate error: in Windows' Sound settings give
  your output the same rate as SuperCollider says (48000 Hz mostly).
- "no instruments in SuperCollider yet": run "2 start SuperDirt.scd" again.


FILES
-----
Settings    %APPDATA%\CyopStudio\TrackerCycles
Copies of instruments for SuperCollider, and log.txt with the last messages
            %LOCALAPPDATA%\TrackerCycles
To remove the app, delete its folder and those two.

Free software (GPL-3.0-or-later, licences folder). Source:
https://github.com/CyopStudio/tracker-cycles
