#!/usr/bin/env python3
"""serlink_bridge.py: the serial link over Wi-Fi (docs/serial-midi.md "Serial link over Wi-Fi", "A machine and an
emulator") to an emulator's serial port on TCP. The machine's modem port sends its bytes as UDP datagrams to port 6811
('ASLK', a 32-bit frame number from 0, the bytes; cart/scsi.c serlink_tick); this script takes them and writes the
bytes to a TCP connection, and sends what comes from it back as such datagrams, up to 512 bytes each, once 512 wait or the first has waited 2 ms
(--wait).

  python3 serlink_bridge.py --tcp HOST:PORT      connect to an emulator that listens (WinUAE TCP://..., qemu
                                                 -serial tcp::PORT,server=on,wait=off); connected again when it closes
  python3 serlink_bridge.py --listen [HOST:]PORT wait for an emulator that connects (MAME -bitb socket.HOST:PORT,
                                                 qemu -serial tcp:HOST:PORT)

The machine's side, by default the computer's own UDP socket on port 6811 (--port): datagrams taken from any sender,
or only from --amiga A.B.C.D (the address the machine prints at its start: "[serlink] DaynaPORT at id ..., address
169.254.x.y"); sent to the sender of the last one taken, before one came to --amiga or as broadcasts to
255.255.255.255 (--broadcast: always). The machine's Serial Options > Wi-Fi Link Peer is this computer's address on
the network (or Any).
--frames HOST:PORT --to HOST:PORT: instead, raw Ethernet frames as qemu's -netdev dgram carries them (test
seriallink), the script playing a host --ip/--mac on that network: frames to the machine's MAC and address once one
of its frames came, before that as Ethernet and IPv4 broadcasts.
Counters at the end (Ctrl-C, SIGTERM or --time seconds): datagrams and bytes each way, frames lost (a gap in the
numbers) and dropped (a number again or back); --report FILE writes them as JSON."""
import argparse, json, select, signal, socket, struct, sys, time

PORT = 6811
MAGIC = b'ASLK'
DATA = 512


def csum(data):
    """RFC 1071: ones' complement of the ones'-complement sum of 16-bit words"""
    if len(data) & 1: data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16: s = (s & 0xFFFF) + (s >> 16)
    return ~s & 0xFFFF


def hostport(s, host='127.0.0.1'):
    h, _, p = s.rpartition(':')
    return (h or host, int(p))


class UdpSide:
    """the machine's datagrams on the computer's own UDP socket"""
    def __init__(self, a):
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.s.bind((a.bind, a.port))
        self.only = a.amiga
        self.dest = None if a.broadcast else ((a.amiga, a.amiga_port) if a.amiga else None)
        self.bcast = ('255.255.255.255', a.amiga_port)
        self.learn = not a.broadcast
        self.port = a.port
        self.local = {}
        self.fd = self.s

    def is_local(self, ip):
        """ip is one of this computer's addresses (a socket can be bound to it)"""
        if ip not in self.local:
            t = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            try: t.bind((ip, 0)); self.local[ip] = True
            except OSError: self.local[ip] = False
            t.close()
        return self.local[ip]

    def recv(self):
        """the datagram's payload ('ASLK' ...); None: from another sender; False: not a datagram of the link"""
        d, src = self.s.recvfrom(4096)
        if src[1] == self.port and self.is_local(src[0]): return None      # our own broadcast, looped back
        if self.only and src[0] != self.only: return None
        if len(d) < 8 or d[:4] != MAGIC: return False
        if self.learn: self.dest = src
        return d

    def send(self, payload):
        self.s.sendto(payload, self.dest or self.bcast)


class FrameSide:
    """the machine's frames on qemu's -netdev dgram (Ethernet II, IPv4, UDP), this end a host --ip/--mac"""
    def __init__(self, a):
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.bind(hostport(a.frames))
        self.to = hostport(a.to)
        self.mac = bytes(int(x, 16) for x in a.mac.split(':'))
        self.ip = socket.inet_aton(a.ip)
        self.only = socket.inet_aton(a.amiga) if a.amiga else None
        self.amac = self.aip = None
        self.ident = 0
        self.fd = self.s
        self.bad = 0

    def recv(self):
        """the link datagram's payload ('ASLK' ...); None: other traffic; False: a frame of the link not taken"""
        f, _ = self.s.recvfrom(4096)
        if len(f) < 50 or f[12:14] != b'\x08\x00' or f[6:12] == self.mac: return None
        ip = f[14:34]
        if ip[0] != 0x45 or ip[9] != 17 or f[36:38] != struct.pack('>H', PORT): return None    # other traffic
        if ip[16:20] not in (self.ip, b'\xff' * 4): return None
        if self.only and ip[12:16] != self.only: return None
        tot = struct.unpack('>H', ip[2:4])[0]
        u = f[34:14 + tot]
        if csum(ip) or len(u) < 16 or struct.unpack('>H', u[4:6])[0] != len(u) or \
                (u[6:8] != b'\0\0' and csum(ip[12:20] + struct.pack('>BBH', 0, 17, len(u)) + u)) or u[8:12] != MAGIC:
            self.bad += 1; return False
        self.amac, self.aip = f[6:12], ip[12:16]
        return u[8:]

    def send(self, payload):
        dm, di = (self.amac, self.aip) if self.amac else (b'\xff' * 6, b'\xff' * 4)
        u = struct.pack('>HHHH', PORT, PORT, 8 + len(payload), 0) + payload
        ck = csum(self.ip + di + struct.pack('>BBH', 0, 17, len(u)) + u) or 0xFFFF
        u = u[:6] + struct.pack('>H', ck) + u[8:]
        h = bytearray(struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(u), self.ident & 0xFFFF, 0, 64, 17, 0, self.ip, di))
        h[10:12] = struct.pack('>H', csum(bytes(h)))
        self.ident += 1
        self.s.sendto(dm + self.mac + b'\x08\x00' + bytes(h) + u, self.to)


class Bridge:
    def __init__(self, a):
        self.a = a
        self.side = FrameSide(a) if a.frames else UdpSide(a)
        self.lsock = self.conn = None
        if a.listen:
            self.lsock = socket.socket(); self.lsock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            self.lsock.bind(hostport(a.listen, '0.0.0.0')); self.lsock.listen(1)
        self.seq = 0                  # our next frame number
        self.rseq = None              # the last number taken
        self.c = dict(datagrams_in=0, datagrams_out=0, bytes_in=0, bytes_out=0, lost=0, dropped=0, not_taken=0,
                      connections=0, bytes_lost_tcp=0)
        self.pending = b''            # bytes from the machine while no TCP connection: kept up to 64 KB
        self.out, self.due = b'', None  # bytes from the emulator not sent yet; when they go

    def say(self, s):
        if not self.a.quiet: print('[bridge] ' + s, flush=True)

    def connect(self):
        if self.a.tcp:
            try: self.conn = socket.create_connection(hostport(self.a.tcp), timeout=2)
            except OSError: self.conn = None; return
        else:
            r, _, _ = select.select([self.lsock], [], [], 0)
            if not r: return
            self.conn, _ = self.lsock.accept()
        self.conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.conn.settimeout(None)
        self.c['connections'] += 1
        self.say('TCP connected (%s)' % (self.a.tcp or self.a.listen))
        if self.pending: self.conn.sendall(self.pending); self.pending = b''

    def from_machine(self):
        d = self.side.recv()
        if d is None: return
        if d is False: self.c['not_taken'] += 1; return
        seq = struct.unpack('>I', d[4:8])[0]
        if self.rseq is not None and seq:
            gap = (seq - self.rseq - 1) & 0xFFFFFFFF
            if gap >= 0x80000000: self.c['dropped'] += 1; return
            self.c['lost'] += gap
        self.rseq = seq
        b = d[8:]
        self.c['datagrams_in'] += 1; self.c['bytes_in'] += len(b)
        if self.conn:
            try: self.conn.sendall(b); return
            except OSError: self.drop()
        self.pending = (self.pending + b)[-65536:]

    def to_machine(self, b, flush=False):
        """b queued; DATA bytes a datagram as they fill, the rest once it has waited --wait ms (an emulator's serial port
        gives its bytes one or a few at a time: a datagram each would overrun the DaynaPORT's queue of frames)"""
        if b and not self.out: self.due = time.time() + self.a.wait / 1000
        self.out += b
        while len(self.out) >= DATA or (self.out and (flush or time.time() >= self.due)):
            p, self.out = self.out[:DATA], self.out[DATA:]
            self.side.send(MAGIC + struct.pack('>I', self.seq) + p)
            self.seq = (self.seq + 1) & 0xFFFFFFFF
            self.c['datagrams_out'] += 1; self.c['bytes_out'] += len(p)
            if self.out: self.due = time.time() + self.a.wait / 1000

    def drop(self):
        self.say('TCP closed')
        try: self.conn.close()
        except OSError: pass
        self.conn = None

    def run(self):
        end = time.time() + self.a.time if self.a.time else None
        last_try = 0
        while end is None or time.time() < end:
            if not self.conn and time.time() - last_try >= 0.5:
                last_try = time.time(); self.connect()
            fds = [self.side.fd] + ([self.conn] if self.conn else [])
            r, _, _ = select.select(fds, [], [], max(0, min(0.1, self.due - time.time())) if self.out else 0.1)
            if self.out: self.to_machine(b'')
            if self.side.fd in r: self.from_machine()
            if self.conn and self.conn in r:
                try: b = self.conn.recv(DATA * 8)
                except OSError: b = b''
                if not b: self.drop()
                else: self.to_machine(b)

    def report(self):
        c = dict(self.c, bad_frames=getattr(self.side, 'bad', 0))
        self.say('datagrams in %(datagrams_in)d, out %(datagrams_out)d; bytes in %(bytes_in)d, out %(bytes_out)d; '
                 'lost %(lost)d, dropped %(dropped)d, not taken %(not_taken)d; TCP connections %(connections)d' % c)
        if self.a.report:
            with open(self.a.report, 'w') as f: json.dump(c, f, indent=1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--tcp', help='HOST:PORT of an emulator that listens')
    g.add_argument('--listen', help='[HOST:]PORT for an emulator that connects')
    ap.add_argument('--port', type=int, default=PORT, help='this end\'s UDP port (6811)')
    ap.add_argument('--bind', default='0.0.0.0', help='this end\'s UDP address (all)')
    ap.add_argument('--amiga', help='the machine\'s IPv4 address: datagrams from it only, sent to it before one came')
    ap.add_argument('--amiga-port', type=int, default=PORT, help='the machine\'s UDP port (6811)')
    ap.add_argument('--broadcast', action='store_true', help='send every datagram to 255.255.255.255')
    ap.add_argument('--frames', help='HOST:PORT: raw Ethernet frames of qemu\'s -netdev dgram taken there')
    ap.add_argument('--to', help='HOST:PORT the frames go to (with --frames)')
    ap.add_argument('--ip', default='169.254.10.20', help='this end\'s address with --frames')
    ap.add_argument('--mac', default='02:00:00:00:00:01', help='this end\'s MAC with --frames')
    ap.add_argument('--wait', type=float, default=2, help='ms the emulator\'s bytes wait for more before a datagram (2)')
    ap.add_argument('--time', type=float, help='seconds to run (default: until Ctrl-C)')
    ap.add_argument('--report', help='the counters as JSON at the end')
    ap.add_argument('--quiet', action='store_true')
    a = ap.parse_args()
    if a.frames and not a.to: ap.error('--frames needs --to')
    b = Bridge(a)
    signal.signal(signal.SIGTERM, lambda *_: (_ for _ in ()).throw(KeyboardInterrupt))
    b.say('the machine\'s side: %s; the emulator\'s: %s' % (('frames ' + a.frames) if a.frames else 'UDP port %d' % a.port,
                                                         ('TCP to ' + a.tcp) if a.tcp else 'TCP on ' + a.listen))
    try: b.run()
    except KeyboardInterrupt: pass
    b.report()
    return 0


if __name__ == '__main__':
    sys.exit(main())
