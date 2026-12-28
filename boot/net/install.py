#!/usr/bin/env python3
"""install.py <hdf> [options]: networking for aos68kmac over the Macintosh's Ethernet port and BlueSCSI's Wi-Fi DaynaPORT, written
onto an AmigaOS system volume image (an HDF / partition image):

  SYS:AmiTCP/...                      AmiTCP/IP 3.0b2 (Aminet comm/net/AmiTCP-bin-30b2.lha: AmiTCP, bin/, db/,
                                      devs/, help/, l/, libs/, serv/, doc/; export/ is not needed)
  SYS:AmiTCP/bin/dhcpc, httpget       ours (make -C net): DHCP client, HTTP/1.0 fetch
  SYS:AmiTCP/bin/startnet             start script: AmiTCP, the connection with a link (the Ethernet port before the
                                      DaynaPORT), ifconfig, DHCP or static fallback, TCP: handler;
                                      messages in T:startnet.log
  SYS:AmiTCP/db/interfaces            + "macether dev=DEVS:Networks/macether.device" and
                                      "dayna dev=DEVS:Networks/daynaport.device"
  SYS:AmiTCP/db/netdb-myhost          (netdb includes it; name servers come from DHCP or static-net)
  SYS:AmiTCP/db/static-net            static fallback (--static), used when no DHCP lease arrives
  SYS:AmiTCP/db/passwd, group         from the archive's -example files (usergroup.library)
  SYS:Libs/usergroup.library, SYS:Devs/netinfo.device
  SYS:Devs/Networks/macether.device   ours (make -C net): SANA-II driver for the Macintosh's Ethernet port, unit 0
  SYS:Modem, SYS:Devs/Networks/macppp.device   the extra Modem (install_modem; extras.py), not made by this command: MacPPP
                                      with ppp-up, ppp-down, Settings and ReadMe (pppcmd.c, macppp.c)
  SYS:Devs/Networks/daynaport.device  ours (make -C net): SANA-II driver for the DaynaPORT on macscsi.device,
                                      unit = SCSI ID
  S:User-Startup                      block between ;BEGIN/;END network: assign, path, run startnet (a block
                                      between the markers of earlier versions, ;BEGIN/;END aosmac68k-net, is
                                      replaced too), in the place of the old one, else at the end
The AmiTCP interfaces are macether0 and dayna<id> (unit = SCSI ID of the DaynaPORT).
BlueSCSI side: NE<id>.hda (empty file) and the Wi-Fi keys of bluescsi.ini.example on the SD card.

Options:
  --amitcp LHA   AmiTCP-bin-30b2.lha (default: $AMITCP_LHA or the Aminet folder of the resources)
  --id N         SCSI ID of the DaynaPORT (file NE<N>.hda on the BlueSCSI SD card), default 4
  --static IP/MASK/GATEWAY[/DNS]   static fallback (default: none, startnet only reports the failure)
  --nostart      install only (no User-Startup block)
  --test URL     test image: startnet runs synchronously at boot with its output and a test sequence
                 (dhcp-net, ping -c 3 <host of URL>, httpget URL) on SER: (serial port A), e.g.
                 --test http://10.0.2.2:8000/aos-net-test.txt
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I net/install.py work/test.hdf --id 4   (needs ../out/net/*: make net)"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol, hostpaths
from hosttool import Refused, lha_files

BUILD = os.path.join(HERE, '..', 'out', 'net')
AMITCP = os.environ.get('AMITCP_LHA', hostpaths.AMINET + 'AmiTCP-bin-30b2.lha')
STARTUP = 'S/User-Startup'
FIBF_SCRIPT = 64                        # dos/dos.h; stopnet, netstat and ch_nfsctl of the archive are scripts too
SCRIPTS = ('AmiTCP/bin/startnet', 'AmiTCP/bin/stopnet', 'AmiTCP/bin/netstat', 'AmiTCP/bin/ch_nfsctl', 'AmiTCP/db/static-net',
           'AmiTCP/bin/nettest')
MARK_B, MARK_E = ';BEGIN network', ';END network'
OLD_MARKS = ((';BEGIN aosmac68k-net', ';END aosmac68k-net'),)   # written by earlier versions, still replaced

# the connections in the order startnet tries them: interface, driver, unit, what it is; @ID@: the DaynaPORT's SCSI ID
CONNECTIONS = (('macether0', 'macether.device', '0', 'the Ethernet port'),
               ('dayna@ID@', 'daynaport.device', '@ID@', 'the DaynaPORT at SCSI ID @ID@'))
DRIVERS = tuple(c[1] for c in CONNECTIONS)

STARTNET = r'''; AmiTCP:bin/startnet (net/install.py): AmiTCP/IP 3.0b2 on the Mac's Ethernet port (macether.device) or the
; BlueSCSI DaynaPORT (daynaport.device over macscsi.device). The connections whose drivers are in DEVS:Networks are
; tried in turn; the first one with a DHCP lease (dhcpc) is used, without any AmiTCP:db/static-net on the first one
; that has a link. Messages: @LOG@
; Interface names are name+unit (AmiTCP 3.0b2 new style): lo0, macether0, dayna@ID@ (unit = SCSI ID); db/interfaces.
; DHCP before an address is known: the interface gets 0.0.0.0 and a host route for 255.255.255.255 straight
; to it (route -interface), so dhcpc's broadcast leaves with source 0.0.0.0 (AmiTCP in_ifinit keeps at
; least the class A mask for 0.0.0.0, so there is no 0/0 interface route). Both go before the next one is tried.
; C:Execute and C:Assign, here and in S:User-Startup: the files, not the resident ones, which a Startup-Sequence takes
; off the resident list while this script still runs ("Resident Execute REMOVE": object is in use).
FailAt 21
Stack 20000
IF EXISTS SYS:System/RexxMast
  SYS:System/RexxMast >NIL:
EndIF
Run >NIL: AmiTCP:AmiTCP
SYS:Rexxc/WaitForPort AMITCP
IF WARN
  Echo @OUT@ "startnet: AmiTCP did not start"
  Skip done
EndIF
AmiTCP:bin/ifconfig @OUT@ lo0 localhost
Set interface none
Set found none
@CONNECTIONS@IF "$found" EQ "none"
  Echo @OUT@ "startnet: no connection, AmiTCP stopped"
  C:Execute AmiTCP:bin/stopnet
  Skip done
EndIF
IF "$interface" EQ "none"
  Set interface $found
EndIF
Echo @OUT@ "startnet: no DHCP lease, AmiTCP:db/static-net on $interface"
C:Execute AmiTCP:db/static-net
Skip up
Lab lease
C:Execute T:dhcp-net
Lab up
C:Assign >NIL: TCP: EXISTS
IF WARN
  Mount TCP: FROM AmiTCP:devs/inet-mountlist
EndIF
AmiTCP:bin/ifconfig @OUT@ $interface
Echo @OUT@ "startnet: done, $interface"
Lab done
'''
# one connection; dhcpc's return codes: 0 a lease, 5 no answer, 6 no link, 10 not tried
CONNECTION = r'''; @WHAT@
IF EXISTS DEVS:Networks/@DRIVER@
  AmiTCP:bin/ifconfig @OUT@ @IF@ 0.0.0.0
  IF $RC GT 0 VAL
    Echo @OUT@ "startnet: not found: @WHAT@"
  ELSE
    Set found @IF@
    AmiTCP:bin/route >NIL: add -host 255.255.255.255 0.0.0.0 -interface
    AmiTCP:bin/dhcpc @OUT@ @IF@ @DRIVER@ UNIT @UNIT@ TO T:dhcp-net
    Set answer $RC
    IF $answer EQ 0 VAL
      Set interface @IF@
      Skip lease
    EndIF
    IF $answer EQ 5 VAL
      IF "$interface" EQ "none"
        Set interface @IF@
      EndIF
    EndIF
    AmiTCP:bin/route >NIL: delete -host 255.255.255.255
    AmiTCP:bin/ifconfig >NIL: @IF@ delete 0.0.0.0
    AmiTCP:bin/ifconfig >NIL: @IF@ down
  EndIF
EndIF
'''


# the drawer of MacPPP (pppcmd.c): its settings as they come, and what the user reads first
MODEM = 'Modem/'
MODEM_SETTINGS = '''; SYS:Modem/Settings: the internet connection that MacPPP makes.
; One NAME=value a line; a line that starts with ";" is not read.
; The password stands here as plain text: whoever uses this system can
; read it.

; The Macintosh's serial port: modem or printer
PORT=modem
; Bits per second between the Macintosh and the modem, 110 to 57600
RATE=57600
; hardware, xonxoff or none
HANDSHAKE=hardware
; ppp or slip
LINK=ppp
; The largest packet, 68 to 1500 bytes
MTU=576

; The modem: take the ";" away and set your provider's number. Without DIAL
; there is no modem but a cable to another computer.
;INIT=ATZ
;DIAL=ATDT5550100

; The login your provider gave you
;USER=name
;PASSWORD=word

; Needed for LINK=slip only: this end's address and the far end's
;LOCAL=192.0.2.10
;PEER=192.0.2.1
; A name server, when the far end gives none
;DNS=192.0.2.53
; A login as text before the link: text awaited and text sent, in turn
;SCRIPT=ogin: name word: "my word"
'''
MODEM_README = '''Internet by Modem

MacPPP connects this system to the internet over a serial port of the Macintosh:
PPP or SLIP, by a modem that it dials, or over a null-modem cable to another
computer. It needs a TCP/IP stack: Internet (AmiTCP) among the extras.

1. Open a Shell and enter: Ed SYS:Modem/Settings
   Take the ";" away before INIT, DIAL, USER and PASSWORD and set your
   provider's number and your login. Menu Project: Save, then Quit.
2. Double-click MacPPP. Its window says "Connected" with the two addresses.
3. The window's close gadget ends the connection and hangs up. From a Shell:
   SYS:Modem/MacPPP, and SYS:Modem/MacPPP STOP to end it.

The password stands in the file Settings as plain text. Whoever can start
this system, or read its disk, can read it.

The name servers of a connection stay entered in AmiTCP after it has ended,
until the next restart.

ppp-up and ppp-down are run by MacPPP when the link is up and when it has
ended: they set AmiTCP's interface and route.
'''


def startnet(devid=4, test=False):
    blocks = ''.join(CONNECTION.replace('@IF@', i).replace('@DRIVER@', d).replace('@UNIT@', u).replace('@WHAT@', w) for i, d, u, w in CONNECTIONS)
    return (STARTNET.replace('@CONNECTIONS@', blocks).replace('@ID@', str(devid)).replace('@OUT@', '>SER:' if test else '>>T:startnet.log')
            .replace('@LOG@', 'serial port A (SER:)' if test else 'T:startnet.log'))


def static_net(spec):
    head = ('; AmiTCP:db/static-net: static configuration used by startnet when DHCP gives no lease;\n'
            '; $interface: the connection startnet chose (macether0, dayna<SCSI ID>)\n')
    if not spec:
        return head + ('; (none configured: net/install.py --static IP/MASK/GATEWAY[/DNS], or edit this file)\n'
                       'Echo "startnet: no static configuration in AmiTCP:db/static-net"\n')
    p = spec.split('/')
    if len(p) not in (3, 4) or not all(re.fullmatch(r'\d+\.\d+\.\d+\.\d+', a) for a in p):
        raise amivol.VolError('--static wants IP/MASK/GATEWAY[/DNS]')
    s = head + 'AmiTCP:bin/ifconfig $interface %s netmask %s\nAmiTCP:bin/route add default %s\n' % tuple(p[:3])
    if len(p) == 4:
        s += 'SYS:Rexxc/RX "ADDRESS AMITCP \'ADD NAMESERVER %s\'"\n' % p[3]
    return s

def unpack(lha):
    """{path: data} of the archive's drawer AmiTCP-3.0b2 without export/"""
    top = 'AmiTCP-3.0b2/'
    try: got = lha_files(lha)
    except Refused as e: raise amivol.VolError(str(e))
    if top + 'AmiTCP' not in got: raise amivol.VolError('Not found: %sAmiTCP in %s' % (top, lha))
    out = {k[len(top):]: d for k, d in got.items() if k.startswith(top) and not k.startswith(top + 'export/')}
    walk = lambda k: [(1, x) for x in k.split('/')[:-1]] + [(0, k.split('/')[-1])]       # the files of a drawer, then its drawers
    return {k: out[k] for k in sorted(out, key=walk)}


def with_block(text, block):
    """S:User-Startup with the block in the place of the one between the marks, else at its end; block '': without one"""
    at = None
    for b, e in ((MARK_B, MARK_E),) + OLD_MARKS:
        while True:
            m = re.search(re.escape(b) + r'.*?' + re.escape(e) + r'\n?', text, re.S)
            if not m: break
            text = text[:m.start()] + text[m.end():]
            at = m.start() if at is None else min(at, m.start())
    if at is None:
        if not block: return text
        text = text.rstrip('\n')
        if text: text += '\n'
        at = len(text)
    return text[:at] + block + text[at:]


def start_block(test=False):
    return (MARK_B + ' (net/install.py)\nAssign AmiTCP: SYS:AmiTCP\nPath AmiTCP:bin ADD\n' +
            ('Execute AmiTCP:bin/startnet\nExecute AmiTCP:bin/nettest\n' if test else 'Run >NIL: C:Execute AmiTCP:bin/startnet\n') + MARK_E + '\n')


def install_driver(vol, build=BUILD, driver='daynaport.device'):
    """one SANA-II driver alone (DRIVERS); vol, build and what is raised: install"""
    vol.makedir('Devs/Networks')
    with open(os.path.join(build, driver), 'rb') as f: data = f.read()
    vol.delete('Devs/Networks/' + driver)
    vol.write('Devs/Networks/' + driver, data)


def install_modem(vol, build=BUILD):
    """MacPPP with its drawer, icons included, and macppp.device; Settings that are there already stay as they are; vol, build and what is raised: install"""
    import extras
    tools = extras.script('amiga', 'install.py')
    picture = vol.read(tools.TEMPLATE)
    drawer = bytearray(vol.read('Storage/Printers.info'))
    drawer[58:66] = b'\x80\0\0\0' * 2                 # do_CurrentX/Y: NO_ICON_POSITION
    text = tools.tool_icon(picture, project=b'SYS:Utilities/MultiView')
    install_driver(vol, build, 'macppp.device')
    if not vol.exists(MODEM[:-1]) and not vol.makedir(MODEM[:-1]): raise amivol.VolError('Not made: the drawer %s' % MODEM[:-1])
    files = [(MODEM[:-1] + '.info', bytes(drawer)), (MODEM + 'MacPPP.info', tools.tool_icon(picture)), (MODEM + 'Settings.info', text),
             (MODEM + 'ReadMe', MODEM_README.encode('latin-1')), (MODEM + 'ReadMe.info', text)]
    if not vol.exists(MODEM + 'Settings'): files.append((MODEM + 'Settings', MODEM_SETTINGS.encode('latin-1')))
    for p, path in ((MODEM + 'MacPPP', os.path.join(build, 'MacPPP')), (MODEM + 'ppp-up', os.path.join(HERE, 'ppp-up')), (MODEM + 'ppp-down', os.path.join(HERE, 'ppp-down'))):
        with open(path, 'rb') as f: files.append((p, f.read()))
    for p, data in files:
        vol.delete(p)
        vol.write(p, data)
        if p in (MODEM + 'ppp-up', MODEM + 'ppp-down'): vol.protect(p, FIBF_SCRIPT)


def install_amitcp(vol, build=BUILD, amitcp=AMITCP, devid=4, static=None, start=True, test=None):
    """AmiTCP/IP with its scripts and the block of S:User-Startup; static, start, test: the options --static, --nostart
    and --test"""
    arc = unpack(amitcp)
    text = lambda s: s.encode('latin-1')
    ours = {}
    for n in ('dhcpc', 'httpget'):
        with open(os.path.join(build, n), 'rb') as f: ours['AmiTCP/bin/' + n] = f.read()
    ifs = arc['db/interfaces'].decode('latin-1')
    for d, line in (('macether.device', "# the Mac's Ethernet port\nmacether dev=DEVS:Networks/macether.device\n"),
                    ('daynaport.device', '# BlueSCSI DaynaPORT (Wi-Fi): unit = SCSI ID\ndayna dev=DEVS:Networks/daynaport.device\n')):
        if d not in ifs: ifs = ifs.rstrip('\n') + '\n' + line
    files = {'AmiTCP/' + p: d for p, d in arc.items()}
    files.update(ours)
    files.update({
        'AmiTCP/bin/startnet': text(startnet(devid, bool(test))),
        'AmiTCP/db/interfaces': text(ifs),
        'AmiTCP/db/netdb-myhost': text('; netdb-myhost (net/install.py): name servers come from dhcpc (T:dhcp-net) or db/static-net\n'),
        'AmiTCP/db/static-net': text(static_net(static)),
        'AmiTCP/db/passwd': arc['db/passwd-example'], 'AmiTCP/db/group': arc['db/group-example'],
        'Libs/usergroup.library': arc['libs/usergroup.library'], 'Devs/netinfo.device': arc['devs/netinfo.device'],
    })
    if test:
        m = re.fullmatch(r'http://([\d.]+)(?::(\d+))?(/\S*)', test)
        if not m: raise amivol.VolError('--test wants http://a.b.c.d[:port]/path')
        # startnet runs first (its messages go to SER: in a test image); results go to SER: line by line
        files['AmiTCP/bin/nettest'] = text(
            'FailAt 21\nEcho >SER: "NETTEST begin"\nType >SER: T:dhcp-net\n'
            'AmiTCP:bin/ping >SER: -c 3 %s\nEcho >SER: "NETTEST ping rc=$RC"\n'
            'AmiTCP:bin/httpget >SER: %s %s PORT %s TO T:nettest.txt\nEcho >SER: "NETTEST httpget rc=$RC"\n'
            'Type >SER: T:nettest.txt\nAmiTCP:bin/httpget >SER: aminet.net /\nEcho >SER: "NETTEST dns+internet rc=$RC"\n'
            'Echo >SER: "NETTEST end"\n' % (m.group(1), m.group(1), m.group(3), m.group(2) or '80'))
    for p in files:
        parts = p.split('/')[:-1]
        for i in range(len(parts)):
            if not vol.exists('/'.join(parts[:i + 1])): vol.makedir('/'.join(parts[:i + 1]))
    for p, data in files.items():
        vol.delete(p)
        vol.write(p, data)
        if p in SCRIPTS: vol.protect(p, FIBF_SCRIPT)
        print('  %s' % p)
    old = vol.read(STARTUP).decode('latin-1') if vol.exists(STARTUP) else ''
    new = with_block(old, start_block(test) if start else '')
    if new != old: vol.replace(STARTUP, text(new))


def install(vol, build=BUILD, amitcp=AMITCP, **options):
    """vol: an open amivol.Volume (or an object with its methods); build: the directory of "make net"; raises
    amivol.VolError, or OSError for a host file that cannot be read"""
    for d in DRIVERS: install_driver(vol, build, d)
    install_amitcp(vol, build, amitcp, **options)


def main():
    a = sys.argv[1:]
    if not a or a[0].startswith('-'): sys.exit(__doc__)
    hdf, opts = a[0], {}
    i = 1
    while i < len(a):
        if a[i] == '--nostart': opts['start'] = False; i += 1
        elif a[i] in ('--amitcp', '--id', '--static', '--test') and i + 1 < len(a): opts[a[i][2:]] = a[i + 1]; i += 2
        else: sys.exit('unknown option %s\n%s' % (a[i], __doc__))
    opts['devid'] = int(opts.pop('id', '4'))
    if not 0 <= opts['devid'] <= 6: sys.exit('--id: SCSI ID 0..6')
    try:
        with amivol.Volume(hdf) as vol: install(vol, **opts)
    except amivol.VolError as e:
        sys.exit(str(e))
    except OSError as e:
        sys.exit('Not read: %s (%s)' % (e.filename, e.strerror))


if __name__ == '__main__':
    main()
