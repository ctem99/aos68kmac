# Serial ports and MIDI

MIDI Clock, serial.device and its MIDI mode, Paula's serial registers, the CAMD driver, SLIP, Kermit and
printing. Index: ../README.md.

## MIDI and the serial ports

Mac MIDI interfaces clock the SCC from outside: they drive a clock on HSKi (pin 2), which the Mac
wires to the channel's CTS and TRxC inputs (Guide to the Macintosh Family Hardware, "Serial I/O
Ports"). Most drive 1 MHz (x32 = 31250 baud), some 0.5 MHz (x16) or 2 MHz (x64).

- Serial Options ▸ MIDI Clock: Automatic, None, 0.5 MHz, 1 MHz, 2 MHz (gadget 160; HWINFO[48] bits
  16-17 modem port, 18-19 printer port; a manual choice sets both). Automatic takes, per port, the
  clock stage 2 measured at the Mac startup (sccclk.h): CTS sampled 4000 times with uneven spacing
  (fewer than 100 changes: no clock, nothing sent), then 64 characters of all ones sent in monosync
  mode with the x1 clock from TRxC and 64 with the baud rate generator at 921.6 kHz; the ratio of the
  RR0 polls while the Tx buffer is full is the ratio of the clocks. TxD stays at mark throughout. A
  clock within 10 % of 0.5, 1 or 2 MHz counts; anything else is None. Log line:
  `[s2] TRxC clock: modem port <kHz> kHz (<n> CTS changes), printer port ...`.
- serial.device MIDI mode: io_Baud 31250 (within 2.5 %) on a port with a MIDI Clock takes receive and
  transmit clock from TRxC (WR11 $28, baud rate generator off) in the clock mode that divides it to
  31250 (WR4 x16, x32 or x64). Without a clock 31250 is refused (SerErr_BaudMismatch): the baud rate
  generator cannot make 31250 within 2.5 % from 3.6864 MHz.
- Serial Options ▸ Paula Serial: Automatic, Modem Port, Printer Port (gadget 161; HWINFO[48] bit 20):
  the SCC channel behind Paula's serial registers ("Paula's serial port" below).
- The debug console (printer port) sends text a MIDI interface would pass to the MIDI devices: with
  a MIDI interface measured on the printer port, Debug Console Automatic resolves to Disabled.

### Paula's serial port

Programs that drive the Amiga serial port themselves (MIDI sequencers, terminal programs, exec's
RawPutChar) find Paula's serial registers on the SCC channel that Serial Options ▸ Paula Serial names
(cart/devices/serial.c, "Paula's serial port"; chip.c custom_write):

- The first SERPER or SERDAT write takes the channel while serial.device has that unit closed; while
  serial.device has it open the writes are dropped (counted in the diagnostic table), and
  serial.device's first open takes the channel back.
- SERPER: 3546895 / (period + 1) baud (PAL colour clock), made by the baud rate generator (nearest
  rate, at most 57600); 31250 within 3 % (periods 109-115, PAL and NTSC values) on a port with a MIDI
  Clock comes from the TRxC clock, as in serial.device's MIDI mode. 8 data bits and 1 stop bit:
  SERDAT's low 8 bits go out (a 7-bit frame then has bit 7 set, a second stop bit); LONG sends 8 bits.
- SERDAT clears SERDATR TBE and TSRE; the SCC's Tx interrupt sets TBE in SERDATR and INTREQ (level 1)
  when the Tx buffer is empty again, as Paula does when the character moves to its shift register.
  TSRE follows RR1 "all sent".
- Received characters wait in a queue of 64 (Paula holds one): SERDATR shows the first with RBF and
  INTREQ RBF (level 5); clearing INTREQ RBF loads the next one. OVRUN comes with the character after
  a loss (SCC overrun or a full queue). RXD reads low while the SCC sees a break.
- ADKCON UARTBRK sends a break (WR5 bit 4).
- TBE and RBF are dispatched by the SCC interrupt itself when the interrupted code is below their
  level, else by the next VIA tick.
- The debug console shares the printer port: Paula Serial on Printer Port with Debug Console Enabled
  mixes the two.

### CAMD driver

`make macmidi` builds out/macmidi, a CAMD driver (amiga/macmidi.c) for MIDI interfaces on the Mac
serial ports, on top of serial.device's MIDI mode. `python3 -I amiga/midi_install.py <hdf>` puts it on
a Workbench volume image as DEVS:Midi/macmidi together with LIBS:camd.library 40.5 (Aminet
mus/midi/camd40; CAMD_LHA = the archive). camd.library loads it when it is first opened; programs
link to the clusters macmidi.out.<n> and macmidi.in.<n>:

| Port | Interface |
|---|---|
| 0 | modem port, bytes as they are |
| 1 | printer port, bytes as they are (serial.device unit 1: Debug Console Disabled) |
| 2-9 | MIDI Timepiece on the modem port, its MIDI ports 1-8 |
| 10 | MIDI Timepiece on the modem port: output to all its ports; input from its other sources |
| 11-18, 19 | the same on the printer port |

- A serial port runs either one plain interface or a MIDI Timepiece; opening the other kind while one
  is open fails. Opening a port without a MIDI Clock for its serial port fails (31250 refused).
- MIDI Timepiece addressing as in Linux sound/drivers/mtpav.c: $F5 n selects port n for the bytes that
  follow, in both directions; a data byte after a port change gets the port's last status byte
  again; real-time bytes go to the current input port. The first open sends $F5 p $FE for p = 0-7
  (the interface's smart routing mode).
- One exec task per serial port in use (priority 20) keeps a read on serial.device and writes what
  ActivateXmit announces; camd.library's transmit and receive functions are called inside
  Disable()/Enable(), as from an interrupt.

### Other serial uses

Modem port = serial.device unit 0; printer port = unit 1 with Debug Console Disabled (Serial Options).
Bit rates 110-57600; 7-wire handshake: HSKo (DTR) out, HSKi (CTS) in, GPi (DCD) as carrier detect.

- AmiTCP/IP over SLIP (a dialled modem, or a null-modem cable to another computer):
  `python3 -I net/slip_install.py <hdf> --local <IP> --peer <IP> [--baud N] [--unit N] [--7wire] [--dns IP]`
  installs AmiTCP/IP 3.0b2 (Aminet comm/net/AmiTCP-bin-30b2.lha) with the archive's rhslip.device
  (`--cslip`: rhcslip.device, header compression), ENVARC:Sana2/rhslip0.config and AmiTCP:bin/startslip,
  started from S:User-Startup. rhslip.device does not dial: the modem gets its dial command first
  (`Echo >SER: "ATDT<number>"` at the line's rate, or a terminal program), then startslip takes the
  line. 7WIRE for a hardware-handshake modem cable above 9600 baud; CD makes the driver follow the
  carrier on GPi.
- PPP, and SLIP that dials: the port's own SANA-II driver `DEVS:Networks/macppp.device` (net/macppp.c) and the command
  `MacPPP` (net/pppcmd.c). `MacPPP [<settings file>]` dials, logs in, makes the link and runs `SYS:Modem/ppp-up` (AmiTCP, the
  interface macppp0 or macppp1, the default route, the name servers); `MacPPP STOP` or Ctrl-C ends the link, tells the modem
  to hang up and runs `SYS:Modem/ppp-down`, which brings back the default route of the network that was there before; the
  name servers of the connection stay entered until AmiTCP is started anew. A double click on its icon does the same with
  `SYS:Modem/Settings` and a window whose close gadget is STOP. The settings, for example (all of them: the head of
  net/pppcmd.c):

      PORT=modem
      RATE=57600
      HANDSHAKE=hardware
      LINK=ppp
      USER=name
      PASSWORD=word
      INIT=ATZ
      DIAL=ATDT5550100

  The password stands in the file as plain text. Without DIAL there is no modem but a cable. LINK=slip needs LOCAL= and
  PEER=, the two addresses, and mostly a login as text, as in `SCRIPT=ogin: name word: "my word"`.
  SCRIPT is for a far end that asks for the login as text before the link: text awaited and text sent in turn, "" for
  nothing. Hanging up is done with `+++` and `ATH`: closing serial.device does not drop HSKo, so a modem set to follow DTR
  (`&D2`) notices nothing. Tried in qemu against bench/ppp_peer.py, which plays the modem and the far end (`--modem`): PPP with
  PAP and with CHAP, SLIP with a text login, busy, a refused login, a call broken off, the start from the icon. Not tried with
  a real modem or a provider.
- Null-modem file transfer: C-Kermit 5A for the Amiga (Aminet comm/misc/C-Kermit-5A,
  kermit/bin/ckiker.exe as C:kermit; serial.device unit 0, shared): `kermit -i -b 9600 -s <file>` and
  `kermit -i -b 9600 -r` against Kermit on the other computer (`-i`: binary; without it line ends are
  converted).
- Printing: `python3 -I amiga/printer_prefs.py <hdf> --driver ImagewriterII --unit 1` copies Workbench
  3.1's ImagewriterII driver from Storage/Printers to DEVS:Printers and writes ENVARC:Sys/printer.prefs
  (serial port, the unit in the PUNT chunk, which the Printer preferences editor of 3.1 does not show);
  printer.device then prints through serial.device at its default rate (Serial Options ▸ Baud Rate;
  9600 for an ImageWriter II). An ImageWriter on the printer port needs Debug Console Disabled.

### Serial link over Wi-Fi

The modem port can be a UDP link through the DaynaPORT of a BlueSCSI (its Wi-Fi bridge; net/bluescsi.ini.example;
qemu: qemupatches/qemu-scsi-daynaport.patch) instead of the SCC: serial.device unit 0, and Paula's serial registers when
Paula Serial is on the modem port, then send their bytes to a peer on the network and take the bytes it sends, so two
machines (or a machine and a program on a computer) talk as over a null-modem cable without one (cart/scsi.c
serlink_tick, cart/devices/serial.c "Wi-Fi link").

- Serial Options ▸ Wi-Fi Link Peer (gadget 162; HWINFO[48] bit 21 and HWINFO[49]; the settings block's [9] bit 21
  and [40], version 8): empty, the modem port is the SCC's; an IPv4 address, the link to that peer; `Any`, the link
  with any sender. On at the next start when macscsi.device finds a DaynaPORT (the first one; the network console of a
  development build uses the same one); the console says `[serlink] DaynaPORT at id <n>, MAC <mac>, address
  169.254.x.y, peer <peer>, UDP port 6811: the modem port's Wi-Fi link`, or `[serlink] no DaynaPORT: the modem port's
  Wi-Fi link stays off` (the bytes written then wait).
- Out: the bytes written are sent from the VIA1 tick, up to 512 in a frame, once 512 wait or 1 ms (4 ticks) after the
  first; in: the DaynaPORT is read (READ(6), one frame a command) every 2 ms (8 ticks), and again at once after a
  frame, while unit 0's receive buffer has room for a frame (half the buffer, at most 512 bytes). Both go straight
  to the 53C96 as the network console's frames, only while no request holds macscsi.device's semaphore (between
  disk commands).
- Addresses: this end has 169.254.x.y from the DaynaPORT's MAC (as the network console); UDP port 6811 both ways.
  Frames go to the peer's MAC and address once a frame of the link came from it, before that as Ethernet and IPv4
  broadcasts. ARP requests for this end's address are answered, so a computer's own UDP socket can send to it (where
  its network has a route to 169.254.0.0/16; otherwise it sends to 255.255.255.255, port 6811). Taken: frames of the
  link to this end's address or as broadcasts, from the peer (any sender with `Any`), with both checksums right.
- Datagram: `ASLK`, the sender's frame number (32 bits, big-endian, from 0 at its start), the bytes. A number after a
  gap counts the frames between as lost (Wi-Fi does not resend broadcasts, and the BlueSCSI queues 20 frames); a
  number at or before the last taken, other than 0 (the peer started again), is dropped. The bytes of a lost frame
  are lost as on a line without handshake.
- The port's settings (baud rate, data bits, parity, handshake) are taken and checked as for the SCC but do not pace
  or shape the bytes; a break is timed and sends nothing; CTS and CD read asserted; xON/xOFF, when on, travel as
  bytes through the link.
- Counters: the cell D_SERLINK (cart/diag.h; HWProbe CART) and, when unit 0 closes, the console line `[serlink] frames
  sent <n>, taken <n>, lost <n>, dropped <n>, not taken <n>; bytes sent <n>, taken <n>; ARP answers <n>, READ(6) <n>,
  bus held <n>, failed <n>`. Measured with bench/serlink against bench/serlink_peer.py, a host peer that
  takes and sends the raw frames of qemu's -netdev dgram; the echo of 8 bytes took a median of 2.2-6.4 ms there in five
  runs (least 1.7 ms, most 125 ms; qemu on a host with a load average of 15-60).

#### Two machines

Two machines with the link, each with the other's address as its Wi-Fi Link Peer (or `Any`), talk as over a null-modem
cable. A machine's address is in its `[serlink] DaynaPORT at id <n>, MAC <mac>, address 169.254.x.y, ...` line at the
start: 169.254.(1 + the MAC's fifth byte modulo 254).(its sixth byte) (cart/scsi.c serlink_find). Until a machine has
taken a frame of the other it sends broadcasts, so neither needs the other's MAC beforehand.

bench/serlink checks a pair: `serlink PAIR A` on one machine and `serlink PAIR B` on the other, started in either order
within 10 minutes of each other. They get in step (each writes `H` every 200 ms until a byte of the other comes, then
`A`, then `S`), A writes 32768 bytes that B compares and B writes 32768 back that A compares, then A writes 1, 8, 64
and 512 bytes 32 times each and B writes them back, each round timed by A's E-clock (timer.device ReadEClock). The
lines go to the Shell (so `serlink PAIR A >S:Probe/Pair.txt` keeps them) and to the debug console. Test seriallink
runs two qemu machines so (MAC 02:00:00:4e:4c:04 and :05, so 169.254.77.4 and 169.254.77.5), then C-Kermit 5A
between them both ways, 6 KB each, as test xfer does with the host.

Latency, two qemu machines on one host (test seriallink, 2026-12-17; A's median round trip per size, two runs): at a
load average of 30-40, 1 byte 6.5 ms, 8 bytes 6.6 ms, 64 bytes 6.3 ms, 512 bytes 7.9 ms, so one way about 3.2 ms for
a byte and 1.4 us for each further byte in the same frame (up to 512), and 32768 bytes each way, one direction after
the other, in 285 ms (230 KB/s); at a load average of 52-74, 17.0, 18.7, 16.2 and 20.5 ms, one way 8.5 ms for a byte
and 3.4 us for each further one, 32768 bytes each way in 928 ms. The fixed part is the link's own pacing more than the network: a byte waits up to 1 ms for more before
its frame goes out (SL_WAIT, 4 VIA1 ticks) and the far end reads the DaynaPORT every 2 ms while no frame comes
(SL_POLL, 8 ticks), then the far task wakes for its read. On a real BlueSCSI the Wi-Fi's own delay comes on top
(not measured yet).

#### A machine and an emulator

boot/serlink_bridge.py joins the link to an emulator's serial port on TCP: it takes the machine's datagrams on the
computer's UDP port 6811 and writes their bytes to the TCP connection, and sends what comes from it as datagrams of
the link (up to 512 bytes each, once 512 wait or the first has waited 2 ms: an emulator's serial port gives its bytes
one or a few at a time, and a datagram for each overran the DaynaPORT's queue of frames in the test, 4,769 of 25,620
lost). `--tcp HOST:PORT` connects to an emulator that listens, `--listen [HOST:]PORT` waits for one that connects;
`--amiga A.B.C.D` takes datagrams from that machine only; replies go to the sender of the last datagram taken
(`--broadcast`: always to 255.255.255.255, for a computer without a route to 169.254.0.0/16). The machine's Wi-Fi
Link Peer is then the computer's address on the network, or `Any`. Counters at the end (Ctrl-C; `--report FILE`).

The serial ports of the emulators on this machine, from their documents or sources (2026-12-17); none takes the
link's datagrams itself (each datagram of the link starts with `ASLK` and the frame number), so each goes through the
bridge by TCP:

- qemu 11.1.2: `-serial tcp:[host]:port[,server=on|off]...` either way; UDP too, `-serial
  udp:[remote_host]:remote_port[@[src_ip]:src_port]` and `-chardev udp` ("Sends all traffic from the guest to a remote
  host over UDP", qemu-options.hx 4837, 4267-4268), but as plain bytes, without the link's header. With the bridge:
  `-chardev socket,id=sa,host=127.0.0.1,port=PORT,server=on,wait=off -serial chardev:sa` (the modem port) and
  `serlink_bridge.py --tcp 127.0.0.1:PORT`.
- WinUAE (its source, /Volumes/osport/resources/tools/amiga/WinUAE): the serial port `TCP://<host>:<port>[/wait]`
  (or `TCP:`) listens for one connection (od-win32/parser.cpp openser 1084-1092, bind and listen 1044-1049;
  od-unix/serial.cpp 146); no UDP. With the bridge: `--tcp <host>:<port>`.
- MAME 0.289 (/opt/homebrew/bin/mame): the Quadra 800's modem port is a slot (`mame macqd800 -listslots`: modem,
  null_modem) whose null modem takes a bitbanger (`mame macqd800 -modem null_modem -listmedia`: bitbanger (bitb));
  a bitbanger `socket.<host>:<port>` is a TCP connection that MAME opens with connect(), listening only for an image
  it creates (src/osd/modules/file/posixsocket.cpp 158-184, 203-205, 238, tag mame0289); no UDP. With the bridge:
  `--listen PORT` and `mame macqd800 -modem null_modem -bitb socket.127.0.0.1:PORT`.
- Basilisk II (macemu source, /Volumes/osport/resources/tools/macintosh/macemu): `seriala` is a device name or
  `|command` run on a pseudo-terminal (src/Unix/serial_unix.cpp 194-205, 560-590); no TCP or UDP serial port (its
  `udptunnel` is for the network, src/prefs_items.cpp 48-49).

Test seriallink runs the bridge with `--frames` (raw Ethernet frames of qemu's -netdev dgram in place of the UDP
socket; the bridge plays a host 169.254.10.20) between machine A's link (peer `Any`) and machine B's SCC on TCP:
serlink PAIR and Kermit as with two linked machines. There the echoes took a median of 7.7, 6.9, 18.0 and 123 ms for
1, 8, 64 and 512 bytes (load average 30-40; 22.5, 20.5, 53.0 and 287 ms at 52-74): the part per byte is B's SCC at
57600 baud (serlink's SETPARAMS), not the link. The bridge's
UDP socket side is checked on the loopback: the bytes both ways, a gap counted lost, a number again dropped, a
datagram without `ASLK` not taken.

## serial.device

cart/devices/serial.c is serial.device. It receives through the SCC interrupt (Mac level 4): the FIFOs
are drained at once, and by every VIA tick as a fallback. The renderer draws at IPL 3, so that the
interrupt gets through, and a long blit drains the FIFOs every 32 lines. Units: "Other serial uses". The
serial configuration word HWINFO[48] (bootcfg.h; the settings block's [9]): "MIDI and the serial ports".
Test: `make sertest`
builds out/sertest, which is to be copied to the Workbench disk and started; the host then runs
`python3 bench/sertest_host.py tcp:127.0.0.1:PORT` (qemu: `-chardev socket,id=sa,host=127.0.0.1,port=PORT,server=on,wait=off
-serial chardev:sa -serial file:B.log`) or `python3 bench/sertest_host.py /dev/cu.usbserial-X` (a
serial adapter on the Mac's modem port, 9600 8N1).
