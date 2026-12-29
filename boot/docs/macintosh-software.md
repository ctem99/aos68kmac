# Macintosh Software Support

Programs for the 68k Mac OS on AmigaOS: the program's own code on the processor, its calls answered by the Mac's ROM and a Mac OS of the user, which runs hidden in a task of AmigaOS.
Extra MacPrograms (install.md "Extras"). Source: ../macprog/. Icons and names of the files: cd-hfs.md. Index: ../README.md.

## Requirements

| Subject | Required |
|---|---|
| Machine | Mac with the ROM of version $067C, checksum $F1ACAD13 (Quadra 610, 650, 800), started with this port |
| Processor | 68040 with MMU |
| Memory | more than 5 MB free, 4 MB of it in one piece, and 2 MB for AmigaOS. The Mac OS gets 16, 8 or 4 MB, the most that leaves these |
| Mac OS | 7.6.1, with a startup System Folder that has System and Finder. Not contained |
| Volume of the Mac OS | HFS, smaller than 4 GB; in an image file: within its first 2 GB |
| AmigaOS | L:MacFileSystem (extra CD and Macintosh Volumes); intuition.library, graphics.library and gadtools.library 37 |
| AROS | runs (build of 2026-12-28) |
| Picasso96 | optional; screens in 256 colours |

## Mac OS

| Place examined | Unit or file |
|---|---|
| Mac partitions of all SCSI drives | macscsi.device, units 8 to 15 |
| CDs with a Mac volume | macscsi.device, unit 7; further CD-ROM drives by their SCSI ID |
| Disk image files of the Early Startup Control | macscsi.device, units 16 to 19 |
| Image files named by the user | `Image File...` in the window below; a bare HFS volume or a disk with a partition map, not compressed, no Disk Copy image |

| Found | Result |
|---|---|
| one that starts | taken |
| several | window "Macintosh Software Support", once; the choice is kept in the settings (below) |
| none | the same window: requirements, ROM, each volume with its state |
| the one kept is gone | another one that starts, or the window |

`OpenMacProgram` without a file opens the preferences program, whose page System has the same list.

| State in the window | Meaning |
|---|---|
| Startable | |
| No startup System Folder, No System file, No Finder, No boot blocks | not in the volume, or not entered in it as the startup folder |
| Version not supported | a Mac OS other than 7.6.1 |
| PowerPC code only | System file without code for the 68000 family |
| Not for this ROM | System older than the Mac |
| HFS Plus volume, Size not supported | "Requirements" |
| Not read (read error), No Macintosh volume, Image file not found | |

## Opening

| From | Way |
|---|---|
| Workbench | double click on the icon of a program, or of a document of a Mac volume; several icons with Shift |
| Shell | name of the program, with documents behind it: `"Mac:Edit II" "Mac:Letter"`; or `OpenMacProgram <file> [<file>...]` |
| Icon copied to an Amiga volume | opens the original (tool type MACFILE) |
| Program on an Amiga volume | a program copied there by a Mac program, with its file `._<name>`; or a MacBinary file, made by `OpenMacProgram COPY <file> <to>`; a plain copy has no resource fork and does not open |

- The program of a document: a running one with the document's creator, the volume's desktop database, the programs of the volume; for texts and pictures without one, SimpleText or TeachText (creator ttxt).
- All Mac programs run in one Mac OS. The first one starts it, the last one ends it. Its extensions: "Extensions".
- Display: a screen of its own, behind the Workbench until the program shows a window. Control Tab: from the Mac's screen to the Workbench and back.

| Screen | Data |
|---|---|
| Size | that of the Workbench |
| Colours | 256 with Picasso96, 16 on the chip set |
| Other size, other colours | preferences program, page Display |

## Extensions

| Subject | Data |
|---|---|
| Loaded | at the start of the Mac OS, in its own order: Extensions, Control Panels, System Folder; writing systems before them |
| Files | of the types INIT, cdev, APPC, RDEV, scri, pext, appe, fext, adev, ddev, ndrv, cbnd, fbnd, tbnd, vbnd, without the Finder flags "invisible" and "no INITs" |
| Standard | all on |
| Off | line `EXTENSIONOFF=<name>` in ENV:Macintosh/Macintosh.prefs (kept: ENVARC:); for all of them `EXTENSIONS=OFF`. Counts from the next start of the Mac OS. The Mac volume is not changed |
| Shift key held while the Mac OS starts | that start without extensions, as on a Mac |
| One that stops the start: an error, 30 s without any progress, a reset of the computer meanwhile | the Mac OS ends, a requester names the extension; it is off from then on |
| A start that stops behind the last one | the next start is one without extensions |
| One that asks something | the Mac's screen comes to the front; with the Mac's windows on the Workbench: its window. One without a window ends the start after 20 s and is off from then on |
| Installed by a Mac installer | loaded from the next start of the Mac OS on, from the file of changes; gone with `OpenMacProgram DISCARDCHANGES` |
| Restart asked for by a Mac program | the Mac OS ends, a requester says so; the next Mac program starts it |

| Start (qemu, Mac OS 7.6.1) | Until a program's window, in s | System heap in KB |
|---|---|---|
| No extensions | 1.6 | 957 |
| The 5 of the CD's System Folder | 2.5 | 1146 |
| 54 | 4.3 | 1869 |

## Open and save

AmigaOS' file requester (asl.library) in place of the Mac's dialogs, on the Mac's screen or above the program's window. Volumes in it: those of AmigaOS, the Mac's disks, Documents.

| Subject | Data |
|---|---|
| Files listed | those that the program opens: its list of types and its own filter |
| Drawer at the start | the one used last; at a program's first save the volume Documents |
| Existing file | one question before it is replaced |
| A Mac disk that AmigaOS shows as well | once; with files kept for Mac programs alone a second time, as `<name> (Mac)`, with these files |
| Program with a dialog of its own | the Mac's dialog, with the Amiga's volumes as disks |
| Preferences program | page Elements, for all programs or one: AmigaOS' requester or the Mac's dialog; page Files: Amiga volumes as disks of the Mac OS or not |

## Amiga volumes

Each mounted volume of AmigaOS is a disk of the Mac OS, a volume mounted or taken out later included. Read and written directly: no copy, no file of changes. An assign is not a disk.

| On the Mac | On the Amiga |
|---|---|
| Data fork | the file |
| Resource fork; type and creator that the file's name and contents do not show; a name that AmigaOS cannot hold | file `._<name>` beside it: AppleDouble, version 2, as macOS names it. Made when one of these is there; renamed and deleted with the file by Mac programs, not by AmigaOS |
| Type and creator without that file | by extension, else by contents: texts, IFF, GIF, JPEG, TIFF, PNG, PDF, sound, archives |
| Text file (type TEXT) | line ends LF and characters ISO Latin-1 on the Amiga, CR and Mac Roman for the Mac program; no character is lost on the way there and back |
| Name longer than 31 characters | cut, with `#`, four digits and the extension |
| Name longer than the Amiga volume takes | cut, with `~` and four digits; the whole one in the file `._<name>` |
| `/` in a name | `_`; the Mac's name in the file `._<name>` |
| Locked | protected from deletion and writing |
| Icon files (.info) | invisible in dialogs |
| Creation date | the date of the last change |
| Size shown | 2 GB at most |
| File open on both sides | read on both; for writing as AmigaOS shares it: a file that an Amiga program holds alone is "in use" for the Mac program |

| End while a file is open | File on the Amiga volume |
|---|---|
| Quit, crash of the program, end of the Mac OS of any kind, Ctrl-C | closed, with all that the program had written |
| Reset, machine switched off | as with an Amiga program that has a file open |

## Documents

| Volume | Saved there |
|---|---|
| Documents | kept in the file SYS:Macintosh/Documents, an HFS volume of a quarter of the free space, 1 to 16 MB, made at the first start. The first save dialog of each program opens on it. On the Workbench as the volume Documents (DOC0:), read and written, while no Mac program runs |
| an Amiga volume | the file itself, for programs of both systems |
| any other Mac volume | nothing: the change goes into a file of its own, SYS:Macintosh/Changes-<number>, and is seen by Mac programs alone. A message says so at the first save |

| Volume Documents | Data |
|---|---|
| While a Mac OS runs | not on the Workbench (DOC0:); back after its end |
| Copy of the image SYS:Macintosh/Documents | refused by AmigaOS while DOC0: has it open |
| Text files | line ends of the Mac (CR); on Amiga volumes LF |
| Files being made in SYS:Macintosh: first start, first change on a Mac volume, a file of changes grown beyond its room | a machine switched off in these seconds can leave the Amiga volume not validated at the next start, as with any program that makes a file on the Fast File System. Saving a document makes no file there |

Never written: hard drive partitions, CDs and image files of Mac volumes, the System Folder in use included; the Mac's parameter RAM.

| File | Holds | `REMOVE` | `REMOVE ALL` |
|---|---|---|---|
| SYS:Macintosh/Documents, Documents.journal | the volume Documents; writes on their way into it | stays | deleted |
| DEVS:DOSDrivers/DOC0 | mount entry of the volume Documents | stays with it | deleted |
| SYS:Macintosh/Changes-<number>.1, .2 | changes of one Mac volume | deleted | deleted |
| SYS:Macintosh/Changes-<number>.old | changes of a volume that was written by another computer or by AmigaOS since | deleted | deleted |
| SYS:Macintosh/Changes-List | the extensions, those in a file of changes included | deleted | deleted |
| SYS:Macintosh/Extensions | how far the start of the Mac OS has come; extensions that have stopped one | deleted | deleted |
| SYS:Macintosh/ParameterRAM | settings that the Mac OS keeps in its parameter RAM | deleted | deleted |
| ENVARC:Macintosh/Macintosh.prefs, the same in ENV: | the settings | deleted | deleted |
| SYS:Prefs/Macintosh Compatibility | the preferences program | deleted | deleted |
| C:OpenMacProgram | the program | replaced, see below | the same |
| C:MacProgramNames, line `C:MacProgramNames` in S:User-Startup | names of Mac programs in the Shell | deleted | deleted |

## Preferences

SYS:Prefs/Macintosh Compatibility. Save: ENVARC: and ENV:, Use: ENV: alone. Presets: SYS:Prefs/Presets. Shell template: `FROM,EDIT/S,USE/S,SAVE/S,PUBSCREEN/K`; tool types ACTION, PUBSCREEN, CREATEICONS.
A setting is on its page when the part that uses it is in the build.

| Page | Setting | In effect |
|---|---|---|
| System | Mac OS and image files; memory: automatic, 4, 8 or 16 MB, less where 2 MB would not stay free | next start of the Mac OS |
| Display | windows on the public screen or a screen of their own; its size (512x342 to 2048x1536) and colours | next start of the Mac OS |
| Elements | what of a window, menu or dialog is AmigaOS' own; double click and key repeat times from the Input preferences or as the Mac OS keeps them | next program opened; key and click times: next start of the Mac OS |
| Files | drawer and size of the volume Documents, until it is made; the changes kept for each Mac volume, `Discard...` | when Documents is made; at once |
| Programs | the settings of page Elements for one program, known by its creator and the name of its file | next program opened |

File: text, one setting a line, `KEY=VALUE`; keys and values in boot/macprog/settings.c. `PROGRAM=<creator> <name>` begins the settings of one program. Lines that a version does not know stay in the file.

## Commands

| Command | Operation |
|---|---|
| `OpenMacProgram [<file>...]` | opens programs and documents; without a file: the preferences program |
| `OpenMacProgram COPY <file> <to>` | writes a Mac file with both forks as a MacBinary file |
| `OpenMacProgram DISCARDCHANGES` | deletes the changes of the Mac volumes (Changes-<number>); the volume Documents stays |
| `OpenMacProgram REMOVE [ALL]` | takes the extra off the running system, as in the table above. Refused while a Mac program runs. Return code 5: the volume Documents stays, with its path in the output |
| `MacProgramNames` | run once by S:User-Startup |

Without the extra, C:OpenMacProgram is a program of the extra CD and Macintosh Volumes: `Not opened: <name> (Macintosh Software Support is not installed)`.

## End

| Cause | Effect |
|---|---|
| Quit of the last program | the Mac OS ends, its memory is given back |
| Ctrl Amiga Esc on the Mac's screen, Ctrl-C to OpenMacProgram, Shut Down, Restart | the same; what a program has not saved is lost |
| crash of a Mac program | the program ends, a requester names it with the error; the others run on |
| system error of the Mac OS | the Mac OS ends, a requester gives the number; AmigaOS runs on |

## Programs tried

qemu, Quadra 800, Mac OS 7.6.1, 2026-12-29. "Shown": the program opened, nothing done with it.

| Program | Result |
|---|---|
| Calculator II | used by keys and mouse, ended by Quit; opened by its icon and by its name in the Shell |
| Edit II | shown; a document handed over at the start and while it ran |
| SimpleText, BBEdit Lite 3.5, HexEdit, Idealiner 3.0 | shown: an empty window or the Open dialog |
| Alpha 4.01 | "Open error: fnfErr", tried without its other files |
| LightningPaint 1.1 | shown; ended by Quit |
| Kid Pix | menus; its frames stay empty |
| Image 1.41 | shown with 256 colours; with fewer, its own message |
| Exploring Mac OS 7.6 | shown, with Apple Guide |
| SimpleText with a QuickTime film | played |
| FreeMIDI 1.31 Installer | installed, with its restart; the extension loaded at the next start |
| AppleScript | a script compiled and run, with the file English Dialect in the System Folder; the CD's System Folder has none |
| FileTyper 1.0, Gestalt 2.7.9, CalendarMaker 2.2.1, CheckList 1.0, Sound Mover | shown |
| FileEdit 3.0 | its own message: the Finder is to be ended |
| Speedometer 3.0 | its own message: file changed |
| ZTerm 1.0.1, Mac Kermit 0.991 | terminal window; no serial port |
| Chipmunk Basic 3.5.6, XLisp 2.0 | prompt |
| Curve Fit 0.7e, MacAstro 1.5 | shown |

## Limits

| Subject | State |
|---|---|
| Quadra 610, 650, 800 | no run recorded on the hardware |
| Mac OS other than 7.6.1, other ROMs, 68030, 68060 | not supported |
| Programs for PowerPC alone; programs that need 24-bit addresses | not opened, with a message |
| Sound | silent |
| Serial ports, printers, network, MIDI | none in Mac programs |
| Mac floppy disks | not seen by Mac programs |
| Programs that drive the Mac's chips: disk formatters, some copy protections | not supported |
| Extensions for hardware that Mac programs do not have here (network, serial ports, CD drives, displays) | loaded, without effect |
| Clipboard | not shared with AmigaOS |
