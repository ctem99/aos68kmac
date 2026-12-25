# Network: the Ethernet port and the BlueSCSI's Wi-Fi

Two SANA-II (revision 2) drivers in DEVS:Networks, and AmiTCP/IP 3.0b2 over whichever of them has a link. `make net`
builds them; net/install.py puts them and AmiTCP on a volume; on the install CD they are the extras Ethernet, WiFi and
AmiTCP (install.md "Extras").

| Driver | Unit | Interface of AmiTCP | Hardware |
|---|---|---|---|
| macether.device 1.0 | 0 | macether0 | the Mac's own Ethernet port: DP83932 (SONIC) of the Quadra 800 |
| daynaport.device 1.1 | SCSI ID | dayna0 to dayna6 | DaynaPORT SCSI/Link, as a BlueSCSI v2 with Wi-Fi emulates it |

| File | Content |
|---|---|
| net/sana2.h, sana2.c | what both have in common: units, openers, requests, the unit's task, statistics, delivery by type, multicast, promiscuous openers refused as before |
| net/device.S | the device's skeleton, the same for both: ROM tag, library vectors, supervisor call |
| net/macether.c, macether.S | the DP83932 |
| net/dayna.c, dayna.S | the DaynaPORT over macscsi.device |
| net/dhcpc.c | the DHCP client |
| net/ethtest.c, netecho.c | the Amiga end of a network test |

## Which connection is used

AmiTCP:bin/startnet (made by net/install.py) tries the connections in this order, each only when its driver is in
DEVS:Networks: macether0, then dayna&lt;SCSI ID&gt;. The first one with a DHCP lease is used. The one before it is taken off
again (its route for 255.255.255.255, its address, `ifconfig down`), so one connection is up at a time. dhcpc's return
code says what happened: 0 a lease, 5 no answer (eight tries of 4 s each, TIMEOUT 30), 6 no link, 10 not tried.

- No link is known on the Ethernet port only: the chip marks a frame that went out without carrier (NCRS), the driver
  counts these (S2_GETSPECIALSTATS, type $18000), and dhcpc gives up after its first 4 s when every frame it sent was
  one of them. qemu's chip never marks one, so this way is **unverified** until it runs on a Quadra; without it an
  Ethernet port without a cable costs the eight tries, 32 s, before the DaynaPORT's turn.
- AmiTCP:db/static-net (net/install.py --static) is used when no connection gets a lease, on the first one that has a
  link ($interface).
- None of them opens, or no driver is there: startnet says so (`startnet: no connection, AmiTCP stopped`) and stops AmiTCP. The drivers are
  looked for at every start and AmiTCP:db/interfaces names both, so a driver that is added later is used from the next start on; AmiTCP
  is not installed again for it.

Messages: T:startnet.log.

A partition whose AmiTCP was put there by an earlier version of the port has a startnet for the DaynaPORT alone: Internet
(AmiTCP) is to be installed again with Ethernet (net/install.py, or Add Compatibility).

### Modem

The extra Modem has a third driver, macppp.device: PPP or SLIP over a serial port, dialled and ended by the user with MacPPP and
not by startnet. serial-midi.md "Internet by Modem".

## macether.device

Sources, by the marks used here: [DS] the DP83932B data sheet in National's Local Area Network Databook of 1992
(resources/docs/macintosh, printed pages 1-288 on), [AN] National's AN-746 (there too), [AP] Apple's SuperMario sources
(Misc/Ethernet.RSRC.rdump 'ecfg' 30, 35 and 36, DeclData/DeclNet/Sonic, OS/InterruptHandlers.a).

| Fact | Value | Source |
|---|---|---|
| Registers | $50F0A000, one every 4 bytes, 32-bit accesses | [AP] |
| Address PROM | $50F08000, 8 bytes whose exclusive or is $FF; the address with the bits of each byte reversed | [AP] |
| DCR while it runs | $802C; DCR2 0 | [AP] |
| Interrupt | level 3 in the GLUE's A/UX mapping, which the port runs in; slot 9 under Mac OS | [AP] InterruptHandlers.a 1421, 1755-1775 |
| Machines | Quadra 800, Centris/Quadra 610 and 650 (the port's machines, loader.md) | NetBSD sys/arch/mac68k/obio/if_sn_obio.c |

Rings in memory: 32 receive buffers of 1524 bytes of which the chip fills one per frame (EOBC 760 words: [DS] 3.4.2),
32 receive descriptors, 8 transmit descriptors, the list for the address filter (the station's address and up to 15
multicast addresses). One page holds all descriptors, 20 pages the buffers, two in each.

### The data cache

The chip is a bus master and reads and writes the RAM itself; the Amiga's RAM is copyback on this port (memory.md), and
the Quadra 800 has no cache snooping (Apple's Developer Note for the Centris 610, 650 and Quadra 800, page 16). So the 21
pages, of fast RAM, belong to the driver alone, and while a unit is open their page descriptors say noncachable, serialized:

- They are changed in supervisor mode with interrupts off: the data cache is pushed and emptied (CPUSHA), the
  descriptors written, the translation caches emptied (PFLUSHA). No line of these pages is in the cache after that, and
  none can get in.
- Serialized: the CPU's accesses reach the RAM in program order, so the word that hands a descriptor to the chip is
  written after the rest of it.
- The chip gets the physical address of each page from the page's descriptor.
- The driver refuses to open when the tables in use are not the cartridge's (the root pointer is compared), as with a
  program that has put tables of its own in place.
- On closing the chip stops first; then the pages get the cache mode they had.

qemu has no data cache, so it cannot show a mistake here: the reasoning rests on the documents, and the proof on the
real machine is open.

### No interrupt

The chip's interrupts stay masked (IMR 0). One at level 3 would come whatever INTENA says, also inside Disable(), so its
handler could call no exec function and would have to wait for the cartridge's next tick. The unit's task looks at the
rings instead, by timer.device: every 2 ms while there is traffic and 0.5 s after it, else every 10 ms. 32 buffers hold
38 ms of frames of full length at 10 Mbit/s (1538 byte times each, 1.23 ms); shorter frames fill them sooner. Frames for
which all descriptors are used are lost and counted (S2_GETGLOBALSTATS, Overruns); the chip is then started again, since
its first revisions do not go on by themselves ([AP] Sonic.a).

### A ColdReboot

The chip would go on writing into the next start's memory. The cartridge's goaway (cart/cart.S) therefore puts it into
software reset first; on a Mac without the chip the bus error is passed over.

### Where qemu differs from the data sheet

The driver follows the data sheet and works with both. qemu 11.1.2, hw/net/dp8393x.c:

| Data sheet | qemu |
|---|---|
| A frame is sent while the CPU goes on; the status has NCRS without a carrier, collisions, underruns | sent inside the write to CR; never NCRS, no collisions; with the link set off the frame is dropped and the status good |
| RBE cleared: the chip reads the next resource descriptor when it needs it (1-325) | read at once, also when the current buffer is unused: one buffer is passed over |
| RSC counts the buffers in its high byte (1-327) | only the packets are counted |
| After a software reset and a new start the descriptor list is read afresh | the end-of-list mark of the list before survives: the first descriptor of the new one is passed with the status 0 |
| RXDIS ends reception after the frame under way | at once |
| The last descriptor's packet sets PKTRX and RDE | RDE only |
| Tally counters for CRC, alignment and missed frames | none |
| SR: the chip's revision | always 4 |
| RESET instruction of the CPU: the chip's reset pin (whether the Quadra connects it is unverified) | resets nothing |

### Not tested on a real Quadra

Everything above ran in qemu only. Open there: the first frame at all, the data cache, the missing carrier, the
collisions of a half-duplex network, overruns at the wire's own speed, the Centris and Quadra 610 and 650.

## daynaport.device

The protocol is in the header of net/dayna.c. The adapter is asked every 20 ms, and again at once while frames come. It
takes multicast addresses and gives none back. The development build's network console (diagnostics.md) and the serial
link over Wi-Fi (serial-midi.md) use the same adapter.
