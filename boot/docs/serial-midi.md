# Serial ports and MIDI

MIDI Clock, serial.device and its MIDI mode, Paula's serial registers, the CAMD driver, PPP and SLIP, Kermit, printing, the serial link over Wi-Fi.
Index: ../README.md.

## MIDI and the serial ports

Mac MIDI interfaces clock the SCC from outside: they drive a clock on HSKi (pin 2), which the Mac wires to the channel's CTS and TRxC inputs (Guide to
the Macintosh Family Hardware, "Serial I/O Ports"). Most drive 1 MHz (x32 = 31250 baud), some 0.5 MHz (x16) or 2 MHz (x64).

| Setting (Serial Options) | Values | Storage |
|---|---|---|
| MIDI Clock | Automatic, None, 0.5 MHz, 1 MHz, 2 MHz | gadget 160; HWINFO[48] bits 16-17 modem port, 18-19 printer port; a manual choice sets both |
| Paula Serial | Automatic, Modem Port, Printer Port | gadget 161; HWINFO[48] bit 20; the SCC channel behind Paula's serial registers ("Paula's serial port" below) |

- MIDI Clock Automatic takes, per port, the clock that stage 2 measured at the Mac startup (sccclk.h). CTS is sampled 4000 times with uneven spacing
  (fewer than 100 changes: no clock, nothing sent). Then 64 characters of all ones are sent in monosync mode with the x1 clock from TRxC and 64 with
  the baud rate generator at 921.6 kHz; the ratio of the RR0 polls while the Tx buffer is full is the ratio of the clocks. TxD stays at mark
  throughout. A clock within 10 % of 0.5, 1 or 2 MHz counts; anything else is None. Log line:
  `[s2] TRxC clock: modem port <kHz> kHz (<n> CTS changes), printer port ...`.
- serial.device MIDI mode: io_Baud 31250 (within 2.5 %) on a port with a MIDI Clock takes receive and transmit clock from TRxC (WR11 $28, baud rate
  generator off) in the clock mode that divides it to 31250 (WR4 x16, x32 or x64). Without a clock 31250 is refused (SerErr_BaudMismatch): the baud
  rate generator cannot make 31250 within 2.5 % from 3.6864 MHz.
- Debug console (printer port): its text would pass through a MIDI interface to the MIDI devices. With a MIDI interface measured on the printer port,
  Debug Console Automatic resolves to Disabled.

### Paula's serial port

For programs that drive the Amiga serial port themselves (MIDI sequencers, terminal programs, exec's RawPutChar), Paula's serial registers are carried
by the SCC channel that Serial Options ▸ Paula Serial names (cart/devices/serial.c, "Paula's serial port"; chip.c custom_write):

- Channel: taken by the first SERPER or SERDAT write while serial.device has that unit closed. While serial.device has it open the writes are dropped
  (counted in the diagnostic table). serial.device's first open takes the channel back.
- SERPER: 3546895 / (period + 1) baud (PAL colour clock), made by the baud rate generator (nearest rate, at most 57600). 31250 within 3 % (periods
  109-115, PAL and NTSC values) on a port with a MIDI Clock comes from the TRxC clock, as in serial.device's MIDI mode. Format: 8 data bits and 1 stop
  bit. SERDAT's low 8 bits go out (a 7-bit frame then has bit 7 set, a second stop bit); LONG sends 8 bits.
- SERDAT clears SERDATR TBE and TSRE. The SCC's Tx interrupt sets TBE in SERDATR and INTREQ (level 1) when the Tx buffer is empty again, as Paula does
  when the character moves to its shift register. TSRE follows RR1 "all sent".
- Received characters wait in a queue of 64 (Paula holds one). SERDATR shows the first with RBF and INTREQ RBF (level 5); clearing INTREQ RBF loads
  the next one. OVRUN comes with the character after a loss (SCC overrun or a full queue). RXD reads low while the SCC sees a break.
- ADKCON UARTBRK sends a break (WR5 bit 4).
- TBE and RBF are dispatched by the SCC interrupt when the interrupted code is below their level, else by the next VIA tick.
- The debug console shares the printer port: Paula Serial on Printer Port with Debug Console Enabled mixes the two.

### CAMD driver

| Subject | Data |
|---|---|
| Driver | out/macmidi (amiga/macmidi.c), made by `make macmidi`; for MIDI interfaces on the Mac serial ports, on top of serial.device's MIDI mode |
| Installation | `python3 -I amiga/midi_install.py <hdf>` on a Workbench volume image: DEVS:Midi/macmidi and LIBS:camd.library 40.5 (Aminet mus/midi/camd40; CAMD_LHA = the archive) |
| Loading | by camd.library, when it is first opened |
| Clusters | macmidi.out.<n> and macmidi.in.<n> |

| Port | Interface |
|---|---|
| 0 | modem port, bytes as they are |
| 1 | printer port, bytes as they are (serial.device unit 1: Debug Console Disabled) |
| 2-9 | MIDI Timepiece on the modem port, its MIDI ports 1-8 |
| 10 | MIDI Timepiece on the modem port: output to all its ports; input from its other sources |
| 11-18, 19 | the same on the printer port |

- A serial port runs either one plain interface or a MIDI Timepiece; opening the other kind while one is open fails. Opening a port without a MIDI
  Clock for its serial port fails (31250 refused).
- MIDI Timepiece addressing as in Linux sound/drivers/mtpav.c: $F5 n selects port n for the bytes that follow, in both directions. A data byte after a
  port change gets the port's last status byte again; real-time bytes go to the current input port. The first open sends $F5 p $FE for p = 0-7 (the
  interface's smart routing mode).
- One exec task per serial port in use (priority 20) keeps a read on serial.device and writes what ActivateXmit announces. camd.library's transmit and
  receive functions are called inside Disable()/Enable(), as from an interrupt.

### Other serial uses

| Subject | Data |
|---|---|
| Modem port | serial.device unit 0 |
| Printer port | serial.device unit 1, with Debug Console Disabled (Serial Options) |
| Bit rates | 110-57600 |

Three extras of the installer CD, all optional, group Connections (install.md "Extras"):

| Extra | Files on the volume |
|---|---|
| Modem, "Internet by Modem" | the drawer SYS:Modem with MacPPP, its Settings and a ReadMe; DEVS:Networks/macppp.device |
| Serial, "Serial Ports" | C:MacSerial with its line in S:User-Startup; DEVS:DOSDrivers/SER1 |
| Kermit, "Kermit File Transfer" | C:kermit |

#### Internet by Modem

| Subject | Data |
|---|---|
| Driver | macppp.device (net/macppp.c), SANA-II |
| Program | MacPPP (net/pppcmd.c) |
| Connection | PPP or SLIP, by a modem that is dialled, or over a cable |
| Requirement | a TCP/IP stack: the extra Internet (AmiTCP) |

1. Enter the provider's number, the user name and the password in the settings file, in a Shell: `Ed SYS:Modem/Settings`. A double click on the icon
   Settings only shows the file.
2. Start the connection with a double click on MacPPP, or in a Shell with `SYS:Modem/MacPPP [<settings file>]`. The window shows "Connected" with the
   rate and the two addresses.
3. End it with the window's close gadget, or in a Shell with `SYS:Modem/MacPPP STOP` or Ctrl-C. A dialled modem is then told to hang up.

**The password stands in the settings file as plain text.** It can be read by anyone who can start the volume or read its disk.

A new installation of the extra leaves an existing Settings file unchanged. Form of a setting: a line NAME=value; a line that begins with ";" is not
read.

| Setting | Value | Without it |
|---|---|---|
| PORT | modem, printer | modem |
| RATE | 110 to 57600, the bits per second between the Mac and the modem | 57600 |
| HANDSHAKE | hardware, xonxoff (PPP only), none | hardware |
| LINK | ppp, slip | ppp |
| MTU | the largest packet, 68 to 1500 bytes | 576 |
| USER, PASSWORD | the login that the far end asks for by PAP or CHAP; at most 63 characters each | none |
| LOCAL, PEER | this end's address and the far end's; needed for SLIP | given by the far end |
| DNS | a name server | given by the far end |
| INIT | a command for the modem before the call, as `ATZ` | none |
| DIAL | the command that dials, as `ATDT5550100` | no modem: a cable to another computer |
| SCRIPT | a login as text before the link: text awaited and text sent, in turn, as `ogin: name word: "my word"`; "" for nothing | none |

- Link up: MacPPP runs `SYS:Modem/ppp-up`. AmiTCP is started if it does not run, and gets the interface macppp0 (macppp1 on the printer port), the
  default route and the name servers.
- Link ended: `SYS:Modem/ppp-down` brings back the default route of the network that was there before. The name servers of the connection stay entered
  until AmiTCP is started anew.
- Hanging up: `+++` and `ATH`. Closing serial.device does not drop HSKo, so a modem set to follow DTR (`&D2`) does not hang up by it.

Null-modem cable, without DIAL, to a computer that runs pppd (**not run**):

    pppd <port> 57600 noauth local crtscts <far>:<near>

`<far>`: address of that computer; `<near>`: address of the Amiga side; noauth: needs administrator's rights on that computer. Source of the options:
pppd's manual page.

| Tested in qemu against bench/ppp_peer.py as modem and far end (`--modem`) | Not tested |
|---|---|
| PPP with PAP on the modem port | a real modem or a provider |
| PPP with CHAP and xonxoff on the printer port | the loss of the carrier during a connection |
| SLIP with a text login | |
| one port after the other in one start | |
| busy; a refused login; a call stopped while it is dialled | |
| the start from the icon | |

SLIP with the driver of the AmiTCP archive, put on a volume image without the installer:
`python3 -I net/slip_install.py <hdf> --local <IP> --peer <IP> [--baud N] [--unit N] [--7wire] [--dns IP]`

| Subject | Data |
|---|---|
| Installed | AmiTCP/IP 3.0b2 (Aminet comm/net/AmiTCP-bin-30b2.lha) with the archive's rhslip.device (`--cslip`: rhcslip.device, header compression), ENVARC:Sana2/rhslip0.config, AmiTCP:bin/startslip |
| Start | from S:User-Startup |
| Dialling | not done by rhslip.device: the modem gets its dial command first (`Echo >SER: "ATDT<number>"` at the line's rate, or a terminal program), then startslip takes the line |
| 7WIRE | for a hardware-handshake modem cable above 9600 baud |
| CD | the driver follows the carrier on GPi |

#### Cables

| Pin of the Mac's port | Direction | Signal |
|---|---|---|
| HSKo | out | DTR |
| HSKi | in | CTS |
| GPi | in | CD, the carrier |

HANDSHAKE=hardware (serial.device's 7WIRE) needs a cable that carries both HSKo and HSKi. With another cable: xonxoff or none, and a lower rate.

#### Serial preferences and SER1:

| Subject | Data |
|---|---|
| serial.device at the open of a port | the rate of the Early Startup Control, 8 data bits, no parity, 1 stop bit, xON/xOFF |
| `C:MacSerial QUIET` in S:User-Startup | the Serial preferences of the volume instead: every first open of a port takes the rate, format, handshake and buffer size that are set there at that moment; a program that sets its own values keeps them |
| `MacSerial PRINTER 0` or `1` | port of a serial printer: the modem port or the printer port |
| SER: | the modem port |
| SER1: | the printer port, with 9600 baud in its mount entry |
| Without the installer | `python3 -I amiga/serial_install.py <hdf>` |
| Not run | a second program that opens a port shared while the first has it; the MIDI rate from the preferences |

#### Kermit

C-Kermit 5A(188) for the Amiga (Aminet comm/misc/C-Kermit-5A): file transfer over a null-modem cable to Kermit on another computer.

    Stack 10000
    kermit -i -b 9600 -s <file>
    kermit -i -b 9600 -r

| Subject | Data |
|---|---|
| `-s` | sends |
| `-r` | receives |
| `-i` | binary; without it line ends are converted |
| Stack | at least 10000, by Kermit's document |
| Port | the modem port, shared; the printer port with `-l serial.device/1` |
| `kermit <* -h` | the options in the Shell's window; without `<*` in a separate window, which closes at once |
| Without the installer | `python3 -I amiga/kermit_install.py <hdf>` |

#### ImageWriter

`python3 -I amiga/printer_prefs.py <hdf> --driver ImagewriterII --unit 1` copies the volume's ImagewriterII driver from Storage/Printers to
DEVS:Printers and writes ENVARC:Sys/printer.prefs (serial port, the unit in the PUNT chunk, which the Printer preferences editor does not show).

- The extra Printer does the same for the modem port, unit 0. `MacSerial PRINTER 1` changes it to the printer port, which needs Debug Console Disabled.
- An ImageWriter II needs 9600 baud. printer.device prints at serial.device's default rate (Serial Options ▸ Baud Rate), or with MacSerial at that of
  the Serial preferences, where RTS/CTS is the handshake for a cable that carries it.

### Serial link over Wi-Fi

The modem port as a UDP link through the DaynaPORT of a BlueSCSI (its Wi-Fi bridge; net/bluescsi.ini.example; qemu:
qemupatches/qemu-scsi-daynaport.patch) instead of the SCC. serial.device unit 0, and Paula's serial registers when Paula Serial is on the modem port,
send their bytes to a peer on the network and take the bytes that it sends. The link takes the place of a null-modem cable between two machines, or a
machine and a program on a computer (cart/scsi.c serlink_tick, cart/devices/serial.c "Wi-Fi link").

Setting: Serial Options ▸ Wi-Fi Link Peer (gadget 162; HWINFO[48] bit 21 and HWINFO[49]; the settings block's [9] bit 21 and [40], version 8).

| Value | Modem port |
|---|---|
| empty | the SCC's |
| an IPv4 address | the link to that peer |
| `Any` | the link with any sender |

- In effect from the next start on, when macscsi.device finds a DaynaPORT (the first one; the network console of a development build uses the same
  one).

  | Console | State |
  |---|---|
  | `[serlink] DaynaPORT at id <n>, MAC <mac>, address 169.254.x.y, peer <peer>, UDP port 6811: the modem port's Wi-Fi link` | on |
  | `[serlink] no DaynaPORT: the modem port's Wi-Fi link stays off` | off; the bytes written wait |
  | `[serlink] DaynaPORT reception not switched on: the Wi-Fi link stays off` | off; the adapter's command to enable reception failed (cart/scsi.c serlink_find) |

- Out: the bytes written are sent from the VIA1 tick, up to 512 in a frame, once 512 wait or 1 ms (4 ticks) after the first.
- In: the DaynaPORT is read (READ(6), one frame a command) every 2 ms (8 ticks), and again at once after a frame, while unit 0's receive buffer has
  room for a frame (half the buffer, at most 512 bytes).
- Both go straight to the 53C96 as the network console's frames, only while no request holds macscsi.device's semaphore (between disk commands).
- Addresses: this end has 169.254.x.y from the DaynaPORT's MAC (as the network console); UDP port 6811 both ways. Frames go to the peer's MAC and
  address once a frame of the link came from it, before that as Ethernet and IPv4 broadcasts. ARP requests for this end's address are answered, so a
  computer's own UDP socket can send to it (where its network has a route to 169.254.0.0/16; otherwise it sends to 255.255.255.255, port 6811).
- Frames taken: those of the link to this end's address or as broadcasts, from the peer (any sender with `Any`), with both checksums right.
- Datagram: `ASLK`, the sender's frame number (32 bits, big-endian, from 0 at its start), the bytes. A number after a gap counts the frames between as
  lost (Wi-Fi does not resend broadcasts, and the BlueSCSI queues 20 frames). A number at or before the last taken, other than 0 (the peer started
  again), is dropped. The bytes of a lost frame are lost as on a line without handshake.
- Settings of the port (baud rate, data bits, parity, handshake): taken and checked as for the SCC, without effect on the pace or the form of the
  bytes. A break is timed and sends nothing. CTS and CD read asserted. xON/xOFF, when on, travel as bytes through the link.
- Counters: the cell D_SERLINK (cart/diag.h; HWProbe CART) and, when unit 0 closes, the console line `[serlink] frames sent <n>, taken <n>, lost <n>,
  dropped <n>, not taken <n>; bytes sent <n>, taken <n>; ARP answers <n>, READ(6) <n>, bus held <n>, failed <n>`.
- Measured with bench/serlink against bench/serlink_peer.py, a host peer that takes and sends the raw frames of qemu's -netdev dgram: the echo of 8
  bytes took a median of 2.2-6.4 ms in five runs (least 1.7 ms, most 125 ms; qemu on a host with a load average of 15-60).

#### Two machines

Setting: on each machine the other's address as its Wi-Fi Link Peer, or `Any`. A machine's address: in its
`[serlink] DaynaPORT at id <n>, MAC <mac>, address 169.254.x.y, ...` line at the start, 169.254.(1 + the MAC's fifth byte modulo 254).(its sixth byte)
(cart/scsi.c serlink_find). Until a machine has taken a frame of the other it sends broadcasts, so neither needs the other's MAC beforehand.

Check of a pair: bench/serlink, `serlink PAIR A` on one machine and `serlink PAIR B` on the other, started in either order within 10 minutes of each
other.

1. Both get in step: each writes `H` every 200 ms until a byte of the other comes, then `A`, then `S`.
2. A writes 32768 bytes that B compares, and B writes 32768 back that A compares.
3. A writes 1, 8, 64 and 512 bytes 32 times each and B writes them back, each round timed by A's E-clock (timer.device ReadEClock).

The lines go to the Shell (so `serlink PAIR A >S:Probe/Pair.txt` keeps them) and to the debug console. Test seriallink runs two qemu machines in this
way (MAC 02:00:00:4e:4c:04 and :05, so 169.254.77.4 and 169.254.77.5), then C-Kermit 5A between them both ways, 6 KB each, as test xfer does with the
host.

Latency, two qemu machines on one host (test seriallink, 2026-12-17; A's median round trip per size, two runs):

| Quantity | Load average 30-40 | Load average 52-74 |
|---|---|---|
| Round trip, 1 byte | 6.5 ms | 17.0 ms |
| Round trip, 8 bytes | 6.6 ms | 18.7 ms |
| Round trip, 64 bytes | 6.3 ms | 16.2 ms |
| Round trip, 512 bytes | 7.9 ms | 20.5 ms |
| One way, a byte | about 3.2 ms | 8.5 ms |
| One way, each further byte in the same frame (up to 512) | 1.4 us | 3.4 us |
| 32768 bytes each way, one direction after the other | 285 ms (230 KB/s) | 928 ms |

The fixed part is the link's own pacing more than the network: a byte waits up to 1 ms for more before its frame goes out (SL_WAIT, 4 VIA1 ticks), the
far end reads the DaynaPORT every 2 ms while no frame comes (SL_POLL, 8 ticks), and then the far task wakes for its read. On a real BlueSCSI the
Wi-Fi's delay is added (not measured).

#### A machine and an emulator

boot/serlink_bridge.py joins the link to an emulator's serial port on TCP. It takes the machine's datagrams on the computer's UDP port 6811 and writes
their bytes to the TCP connection, and sends what comes from it as datagrams of the link: up to 512 bytes each, once 512 wait or the first has waited
2 ms. An emulator's serial port gives its bytes one or a few at a time, and a datagram for each overran the DaynaPORT's queue of frames in the test
(4,769 of 25,620 lost).

| Option | Function |
|---|---|
| `--tcp HOST:PORT` | connects to an emulator that listens |
| `--listen [HOST:]PORT` | waits for one that connects |
| `--amiga A.B.C.D` | takes datagrams from that machine only |
| `--broadcast` | replies always to 255.255.255.255, for a computer without a route to 169.254.0.0/16; without it to the sender of the last datagram taken |
| `--report FILE` | writes the counters, which are shown at the end (Ctrl-C), to a file |

Wi-Fi Link Peer of the machine: the computer's address on the network, or `Any`.

Serial ports of emulators, from their documents or sources (2026-12-17). None takes the link's datagrams directly (each
starts with `ASLK` and the frame number), so each goes through the bridge by TCP:

- qemu 11.1.2: `-serial tcp:[host]:port[,server=on|off]...`, listening or connecting. UDP too,
  `-serial udp:[remote_host]:remote_port[@[src_ip]:src_port]` and `-chardev udp` ("Sends all traffic from the guest to a remote host over UDP",
  qemu-options.hx 4837, 4267-4268), but as plain bytes, without the link's header. With the bridge:
  `-chardev socket,id=sa,host=127.0.0.1,port=PORT,server=on,wait=off -serial chardev:sa` (the modem port) and
  `serlink_bridge.py --tcp 127.0.0.1:PORT`.
- WinUAE (source: https://github.com/tonioni/WinUAE, commit b6d970ca435f of 2026-11-29): the serial port `TCP://<host>:<port>[/wait]` (or `TCP:`)
  listens for one connection (od-win32/parser.cpp openser 1084-1092, bind and listen 1044-1049; od-unix/serial.cpp 146); no UDP. With the bridge:
  `--tcp <host>:<port>`.
- MAME 0.289: the Quadra 800's modem port is a slot (`mame macqd800 -listslots`: modem, null_modem) whose null modem takes a
  bitbanger (`mame macqd800 -modem null_modem -listmedia`: bitbanger (bitb)). A bitbanger `socket.<host>:<port>` is a TCP connection that MAME opens
  with connect(), listening only for an image it creates (src/osd/modules/file/posixsocket.cpp 158-184, 203-205, 238, tag mame0289); no UDP. With the
  bridge: `--listen PORT` and `mame macqd800 -modem null_modem -bitb socket.127.0.0.1:PORT`.
- Basilisk II (source: https://github.com/cebix/macemu, commit 41db11dc of 2026-11-26): `seriala` is a device name or `|command` run on a
  pseudo-terminal (src/Unix/serial_unix.cpp 194-205, 560-590); no TCP or UDP serial port (its `udptunnel` is for the network, src/prefs_items.cpp
  48-49).

Test seriallink runs the bridge with `--frames` (raw Ethernet frames of qemu's -netdev dgram in place of the UDP socket; the bridge is a host
169.254.10.20) between machine A's link (peer `Any`) and machine B's SCC on TCP: serlink PAIR and Kermit as with two linked machines. Median of the
echoes:

| Bytes | Load average 30-40 | Load average 52-74 |
|---|---|---|
| 1 | 7.7 ms | 22.5 ms |
| 8 | 6.9 ms | 20.5 ms |
| 64 | 18.0 ms | 53.0 ms |
| 512 | 123 ms | 287 ms |

The part per byte is B's SCC at 57600 baud (serlink's SETPARAMS), not the link. The bridge's UDP socket side is checked on the loopback: the bytes both
ways, a gap counted lost, a number again dropped, a datagram without `ASLK` not taken.

## serial.device

| Subject | Data |
|---|---|
| Source | cart/devices/serial.c |
| Reception | by the SCC interrupt (Mac level 4), which drains the FIFOs at once; by every VIA tick as a fallback |
| Renderer | draws at IPL 3, so that the interrupt gets through; a long blit drains the FIFOs every 32 lines at least |
| Request sent again while it waits | keeps its one place in the queue, answered once (cart/devices/romdev.c dev_waits); QuadraComposer's MIDI task does so before it ends |
| Units | "Other serial uses" |
| Configuration word | HWINFO[48] (bootcfg.h; the settings block's [9]): "MIDI and the serial ports" |

Test: `make sertest` builds out/sertest, which is to be copied to the Workbench disk and started. The host then runs one of:

| Connection | Command on the host |
|---|---|
| qemu: `-chardev socket,id=sa,host=127.0.0.1,port=PORT,server=on,wait=off -serial chardev:sa -serial file:B.log` | `python3 bench/sertest_host.py tcp:127.0.0.1:PORT` |
| a serial adapter on the Mac's modem port, 9600 8N1 | `python3 bench/sertest_host.py /dev/cu.usbserial-X` |
