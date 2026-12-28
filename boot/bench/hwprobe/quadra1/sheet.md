# Quadra run 1: what to do at the Mac

What is written: only files and test areas of the card (reports in S:Probe, a scratch area made for the SCSI test, the
card's settings block in part C, `Hardware test.txt` in part E, the file `CD32 NVRAM` in part H). No other disk is
written, and neither the Mac's ROM nor any boot block. The Mac's parameter RAM is written in two cases only, both of
which this sheet avoids:

- The Mac is set to 24-bit addressing: the card sets it to 32-bit (one byte of the parameter RAM) and restarts the Mac
  once. To see to it yourself: under Mac OS, control panel Memory, 32-Bit Addressing On, before the card is put in. When
  that panel has no such choice, there is nothing to do.
- A Display Mode of another size is saved in part C: the Mac's own default screen mode is changed. So take the same size only.

The sign of both: right after it was switched on the Mac restarts once by itself (the start-up sound comes twice). Note it.

## Card

1. On the BlueSCSI's SD card: `HD00_512.hda` (the start disk, SCSI ID 0) and `CD3 PDMA.iso` (a CD, SCSI ID 3).
   No other image and no other device of the Mac, its internal hard disk included, may have the ID 0 or 3. When the Mac has a
   CD-ROM drive of its own at ID 3, name the second file `CD5 PDMA.iso`: the script reads ID 3 and ID 5, one of them says
   "Not opened", which is right.
2. Connect or remove SCSI devices only while the Mac is off. The floppy drive is empty. Monitor of at least 640 x 480.
   Loudspeakers or headphones on the sound output, turned low.
3. Paper for notes.

Words used below:

- "Off and on": the power switch, with some seconds between.
- "A Shell": Command-E (Command is the Amiga's right Amiga key), type `NewShell`, Return. A window "AmigaShell" opens; the lines
  of this sheet are typed there, each ended with Return.
- "The menu": off and on with the mouse button held down from the start-up sound until the screen "Early Startup Control" is
  there. If the Workbench comes instead, the button was let go too early: again.

A normal start: start-up sound, black bars at the top of the screen, then the Workbench: a grey screen with the icons
"Ram Disk" and "WB31" at the top left. If Mac OS from another disk starts instead: Mac off, take that disk off the SCSI bus, on
again. A box "... is not supported yet" or "Not started: ...": note its text and stop here. If nothing of this has come after five
minutes: note what the screen shows, off and on; if it is the same a second time, stop here and bring the card back as it is.

## A. The script (in the emulator 6 to 11 minutes; at the Mac not yet measured)

1. Switch the Mac on and wait for the Workbench. Note the time this took.
2. Use the mouse and the keyboard for about three minutes: move windows, open drawers, type into a Shell. Note any moment in
   which one of them stood still. Then close all windows but the Workbench's.
3. The icon "WB31" must be the second one from the top at the left edge, free of windows (its middle 52 points from the
   left, 72 from the top).
4. Command-E, type this and press Return:

       Execute S:Quadra1

   (icon elsewhere: `Execute S:Quadra1 ICON=x,y` with its middle.)
5. A window "Quadra run 1" opens at the bottom and shows a line for each measurement as it starts. Leave mouse and keyboard
   alone until it says "All done." The pointer moves, windows and screens open and close, and tones sound: all of that
   is the script. A measurement that fails is passed over by itself. If no window opens within a minute: type the line again.
6. A hang: the same last line for 15 minutes, a frozen picture, or a requester or a red message. Note the last line and
   what the screen shows, off and on, wait for the Workbench, and type the line of step 4 again: it goes on
   behind the measurement that hung. (Step 2 is not repeated.) Should it say for more than ten minutes that the volume is not
   ready to be written, or a requester "Error validating" appear: stop here and bring the card back as it is.
7. After "All done." note the time it took; off and on.

Every command from here on ends with "Saved: " and a name. Switch the Mac off only after that line. "Not saved: " instead: type the
line once more; the second time, note it and go on. A command that hangs (nothing new for 15 minutes, a frozen picture, a red
message): note it and what the screen shows, off and on, and go on with the next one.

## B. Two commands that need you

In a Shell, one after the other:

1. `Execute S:Q Display50 DISPLAY50`
   The picture changes to 50 Hz for 10 seconds. The window then says "Press Return within 10 seconds if the monitor shows a
   steady picture". Press Return only when it is steady; otherwise wait, it changes back by itself. Note what the
   monitor showed (steady, rolling, black, a message) and whether you pressed Return. After Return the 50 Hz stay until
   the next off and on. If it says that the display did not take the timing, there is nothing to press.
2. `Execute S:Q EASC_listen EASC`
   Listen: six tones of a second each. Note for each of them: left, right, both, or nothing. If you can, play music into
   the sound input meanwhile.

## C. Other colour depths (one start for each)

Here the button is **Save**, not Use: Display Mode is read at the next start of the Mac, and only a saved one counts (stage2.c,
vid_setup: `if (!saved || !c->disp) return cur;`, line 482). Save writes the settings block of the card's payload
partition and the drives record beside it (bootmenu.c, SaveSettings, line 3829). It does not write the parameter RAM.

1. Size and depth the Mac has now: in a Shell `C:Search S:Probe/DAFB_default.txt "Frame buffer"` shows them, for example
   "640 x 480, 8 bit" (the report is from part A). Note them.
2. The menu. Click "Hardware Options...". The button beside "Display Mode" shows "Automatic (Macintosh Default)". Each click on it
   shows the next choice, for example "640x480 32 Bit". Click until it shows the **same size** with another depth (8 Bit, 16 Bit or
   32 Bit). Take no other size. If you clicked past it, click on: the list starts again.
3. Click "Save". The first page comes back. Off and on, no button held.
4. The Workbench comes. With 16 or 32 bits it is coarser than before (letters twice as high): that is right. In a Shell:
   `Execute S:Q DAFB_16 DAFB`, the number being the depth chosen (`DAFB_8`, `DAFB_16`, `DAFB_32`). Note the depth. The line
   "Not run: VRAM tests (no test area ...)" is no fault: the picture fills the video RAM then.
   If the screen stays black or unreadable instead: off, note the depth, and leave the other parts: bring the card back. The
   setting is on the card only; without the card the Mac starts as before.
5. Again from 2 for each other depth of the same size in the list; the depth the Mac had in part A is already measured.
6. At the end: the menu, "Hardware Options...", Display Mode back to "Automatic (Macintosh Default)", "Save", off and on.

## D. Cache settings (two starts)

Here the button is **Use**: it counts for the next start by "Boot" only and nothing is written.

1. The menu. Click "CPU Options...". Click the button beside "CPU Caches" until it shows "Write-Through". Click "Use", then on
   the first page "Boot". The Amiga starts anew, without the Mac's start-up sound. In a Shell:
   `Execute S:Q Coherency_WT COHERENCY`
2. The same with "Data Only": `Execute S:Q Coherency_DO COHERENCY`
3. Off and on: the setting is gone, as it was not saved.

## E. Hardware test

1. Off and on with the key D held down until a black screen with the line "Hardware test (Macintosh hardware, without AmigaOS)" is
   there. (If the Workbench comes: again, D pressed earlier.)
2. Press Return, or wait: it starts by itself after 10 seconds. Do not press W: that is the floppy write test.
3. Lines with PASS, FAIL and CHECK run through, with test pictures and tones between them. It takes some minutes. Note anything
   wrong in the pictures, and where the tones sounded.
   FAIL lines need no note: they are in the report.
4. At the end it says "Report written: Hardware test.txt" and "Done. A key or the mouse button restarts the Macintosh." Press a
   key. If it says "Not written: report": note the words in the brackets.
   Nothing new for 15 minutes: note the last line, off and on, go on with the next part.

## F. Slow card (only if you like)

1. Mac off. In the SD card's `bluescsi.ini`, under `[SCSI]`, the line `DataPhaseDelay=65535` (a new text file with these two
   lines, if there is none). The start is then very slow: wait up to 30 minutes for the Workbench. If it does not come, take
   the line out, note it, and leave this part.
2. In a Shell: `Execute S:Q PDMA_slow PDMA WRITE SIZE=8192`, then
   `Execute S:Q PDMA_CD_slow PDMA UNIT=3` (UNIT=5 with the CD at ID 5). Here a wait of an hour is no hang.
3. Mac off. Take the line out again.

## G. The interrupt button

In a Shell: `Execute S:Q NMI NMI`. When the window says "Window 1", press the interrupt button on the Mac about once a second for
15 seconds. When it says "Window 2", hold Command and press the Power key a few times, again for 15 seconds. Count and note
how often you pressed each. After a press the window may stand still for some seconds, then it goes on. At the end it
says "Saved: NMI". If it does not go on within 15 minutes: note at which press it stopped, off and on.

## H. A CD over the CD32's chips (only if you like; last)

It reads the data CD of the card (`CD3 PDMA.iso`) as the Amiga CD32 does. It also writes 32 bytes to the CD32's memory for saved
games, which is the file `CD32 NVRAM` of the card.

1. The menu. Click "Hardware Options...", there under Chip Set "CD32", then "Use", then on the first page "Boot".
2. In a Shell: `Execute S:CD32`. For about half a minute nothing is seen. Then lines with "[akitest]" appear, most of them ending
   with "ok", and "Saved: Akiko". The lines are in the report; note only a hang (nothing for 15 minutes).
3. Off and on: the setting is gone, as it was not saved.

## Bring back

1. Mac off. The file `HD00_512.hda` from the SD card, copied to `boot/runs/quadra1/back/HD00_512.hda`. Do not start the Mac from the
   card between the last step and the copy.
2. The notes: a restart by itself, the times (A1, A7), moments the mouse or keyboard stood still (A2), the last line at each hang
   (A6), the 50 Hz picture (B1), the six tones (B2), the first depth and the depths tried (C), the pictures and tones (E), the number of
   presses (G), and every "Not saved".

`Type S:Quadra1-Build` in a Shell shows what the card was built from.
