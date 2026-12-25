#!/usr/bin/env python3
"""ppp_peer.py tcp:HOST:PORT [options]: the far end of a PPP or SLIP line on a TCP connection, e.g. qemu's modem port, for
net/macppp.device. PPP: LCP (RFC 1661, 1662), PAP (RFC 1334) or CHAP MD5 (RFC 1994), IPCP (RFC 1332) with name servers
(RFC 1877); SLIP: RFC 1055. It asks, as access servers do, for things a small PPP has not got (the multilink MRRU option,
compression of data and of IP heads) and prints how they are refused, answers ICMP echo requests to its address and
prints one line per event. Bytes outside frames (the loader's console text) are dropped.
  --mode ppp|slip     default ppp
  --auth none|pap|chap   the login asked for, default none; --user U, --password P: what is right
  --refuse            the login is refused, right or not
  --give IP           the address given to the other end (default 192.0.2.10), --peer IP this end's (192.0.2.1)
  --dns IP            the name server given; may be there twice
  --count N           echo requests that must be answered (default 3)
  --end               after them this end ends the link (PPP)
  --wait S            seconds until it gives up (default 600)
  --modem             a modem stands before it: AT commands are answered, ATDT with CONNECT, and +++ and ATH end the call
  --result TEXT       the answer to a call instead of CONNECT; may be there more than once, for the first calls in turn
  --login             login: and Password: asked for as text before the frames, with --user and --password
With --modem the run ends with ATH, and return code 0 needs it. Return code 0: N echo replies, then a Terminate-Request by the other end or with --end its Terminate-Ack (PPP), or 2 s (SLIP); with --refuse: the login
refused and the other end's end of the link acknowledged."""
import argparse, hashlib, os, select, socket, struct, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from slip_peer import csum, slip

LCP, PAP, CHAP, IPCP, IP, CCP = 0xc021, 0xc023, 0xc223, 0x8021, 0x0021, 0x80fd
NAMES = {LCP: 'LCP', PAP: 'PAP', CHAP: 'CHAP', IPCP: 'IPCP', CCP: 'CCP'}
CODES = {1: 'Configure-Request', 2: 'Configure-Ack', 3: 'Configure-Nak', 4: 'Configure-Reject', 5: 'Terminate-Request',
         6: 'Terminate-Ack', 7: 'Code-Reject', 8: 'Protocol-Reject', 9: 'Echo-Request', 10: 'Echo-Reply', 11: 'Discard-Request'}

def fcs16(b):
    f = 0xffff
    for c in b:
        f ^= c
        for _ in range(8): f = (f >> 1) ^ (0x8408 if f & 1 else 0)
    return f

def ppp(proto, info, accm):
    b = b'\xff\x03' + struct.pack('>H', proto) + info
    b += struct.pack('<H', fcs16(b) ^ 0xffff)
    out = bytearray(b'\x7e')
    for c in b:
        if c in (0x7d, 0x7e) or (c < 0x20 and accm >> c & 1): out += bytes((0x7d, c ^ 0x20))
        else: out.append(c)
    return bytes(out + b'\x7e')

def options(b):
    r = []
    while b:
        if len(b) < 2 or b[1] < 2 or b[1] > len(b): return None
        r.append((b[0], b[2:b[1]])); b = b[b[1]:]
    return r

def pack(opts): return b''.join(bytes((t, len(v) + 2)) + v for t, v in opts)

def shown(opts): return ' '.join('%d:%s' % (t, v.hex() or '-') for t, v in opts) or 'no option'

def echo(pkt, me):
    """the answer to an ICMP echo request to me, else None; prints what the packet is"""
    if len(pkt) < 20 or pkt[0] >> 4 != 4: return None
    ihl, total = (pkt[0] & 15) * 4, pkt[2] << 8 | pkt[3]
    if csum(pkt[:ihl]) or total > len(pkt): say('dropped: IP packet of %d bytes, damaged' % len(pkt)); return None
    pkt = pkt[:total]
    src, body = pkt[12:16], pkt[ihl:]
    say('packet from %s to %s, protocol %d, %d bytes' % (socket.inet_ntoa(src), socket.inet_ntoa(pkt[16:20]), pkt[9], total))
    if pkt[16:20] != me or pkt[9] != 1 or len(body) < 8 or body[0] != 8 or csum(body): return None
    rep = b'\0\0\0\0' + body[4:]
    rep = rep[:2] + struct.pack('>H', csum(rep)) + rep[4:]
    h = bytearray(pkt[:ihl]); h[8] = 64; h[12:16], h[16:20] = me, src; h[10:12] = b'\0\0'
    h[10:12] = struct.pack('>H', csum(bytes(h)))
    return bytes(h) + rep

def say(s): print(s, flush=True)

class Peer:
    def __init__(self, a, s):
        self.a, self.s = a, s
        self.me, self.give = socket.inet_aton(a.peer), socket.inet_aton(a.give)
        self.dns = [socket.inet_aton(d) for d in a.dns]
        self.magic = os.urandom(4)
        self.replies, self.refused, self.over = 0, False, None
        self.reset()

    def reset(self):
        auth = {'none': [], 'pap': [(3, b'\xc0\x23')], 'chap': [(3, b'\xc2\x23\x05')]}[self.a.auth]
        self.want = {LCP: [(2, b'\0\0\0\0')] + auth + [(5, self.magic), (7, b''), (8, b''), (17, b'\x05\xdc')],
                     IPCP: [(2, b'\0\x2d\x0f\x01'), (3, self.me)]}
        self.ours, self.theirs, self.id, self.sent = {}, {}, {LCP: 0, IPCP: 0}, {}
        self.accm, self.theiraccm, self.phase = 0xffffffff, 0xffffffff, 'LCP'

    def send(self, proto, code, ident, data=b''):
        self.s.sendall(ppp(proto, struct.pack('>BBH', code, ident, len(data) + 4) + data, 0xffffffff if proto == LCP else self.accm))

    def request(self, proto):
        self.id[proto] = self.id[proto] + 1 & 255
        self.ours[proto] = False; self.sent[proto] = time.time()
        say('%s: Configure-Request sent: %s' % (NAMES[proto], shown(self.want[proto])))
        self.send(proto, 1, self.id[proto], pack(self.want[proto]))

    def tick(self):
        for proto, phase in ((LCP, 'LCP'), (IPCP, 'IPCP')):
            if self.phase == phase and proto in self.sent and not self.ours[proto] and time.time() - self.sent[proto] > 3: self.request(proto)

    def verdict(self, proto, opts):
        """what is wrong with the other end's request: (code, options)"""
        rej, nak = [], []
        for t, v in opts:
            if proto == LCP:
                if t not in (1, 2, 5, 7, 8): rej.append((t, v))
            elif t == 3:
                if v != self.give: nak.append((3, self.give))
            elif t in (129, 131) and self.dns:
                d = self.dns[0 if t == 129 else -1]
                if v != d: nak.append((t, d))
            else: rej.append((t, v))
        return (4, rej) if rej else (3, nak) if nak else (2, opts)

    def opened(self, proto):
        if not (self.ours.get(proto) and self.theirs.get(proto)): return
        if proto == LCP:
            self.accm, self.phase = self.theiraccm, 'login'
            say('LCP opened, characters escaped to the other end: %08x' % self.accm)
            if self.a.auth == 'none': self.network()
            elif self.a.auth == 'chap':
                self.challenge = os.urandom(16)
                say('CHAP: Challenge sent'); self.send(CHAP, 1, 77, b'\x10' + self.challenge + b'farend')
        elif self.phase != 'up':
            self.phase = 'up'
            say('IPCP opened: %s here, %s there' % (self.a.peer, self.a.give))
            self.send(LCP, 9, 200, self.magic + b'still there?')

    def network(self):
        self.phase = 'IPCP'; self.request(IPCP)
        self.send(CCP, 1, 1, pack([(26, b'\x78\0')]))

    def control(self, proto, p):
        if len(p) < 4 or p[2] << 8 | p[3] > 65535: return
        code, ident, n = p[0], p[1], p[2] << 8 | p[3]
        if n < 4 or n > len(p): say('%s: wrong length' % NAMES[proto]); return
        d = p[4:n]
        if code in (1, 2, 3, 4):
            opts = options(d)
            if opts is None: say('%s: %s with a wrong option length' % (NAMES[proto], CODES[code])); return
            say('%s: %s received: %s' % (NAMES[proto], CODES[code], shown(opts)))
        else: say('%s: %s received' % (NAMES[proto], CODES.get(code, 'code %d' % code)))
        if code == 1:
            if self.ours.get(proto) and self.theirs.get(proto):
                say('%s: begun anew' % NAMES[proto])
                if proto == LCP: self.reset()
                else: self.phase = 'IPCP'; del self.sent[proto]
            if proto not in self.sent: self.request(proto)
            code, out = self.verdict(proto, opts)
            if proto == LCP: self.theiraccm = ([struct.unpack('>I', v)[0] for t, v in opts if t == 2] or [0xffffffff])[0]
            say('%s: %s sent: %s' % (NAMES[proto], CODES[code], shown(out)))
            self.send(proto, code, ident, pack(out))
            self.theirs[proto] = code == 2
            self.opened(proto)
        elif code in (2, 3, 4) and ident != self.id[proto]: say('%s: not the last request, dropped' % NAMES[proto])
        elif code == 2: self.ours[proto] = True; self.opened(proto)
        elif code in (3, 4):
            for t, v in opts:
                self.want[proto] = [(x, v if code == 3 else w) for x, w in self.want[proto] if x != t or code == 3]
            self.request(proto)
        elif code == 5:
            self.send(proto, 6, ident)
            if proto == LCP: self.over = time.time() + 1; self.phase = 'ended'
        elif code == 6 and proto == LCP and self.a.end: self.over = time.time(); self.phase = 'ended'
        elif code == 8: say('refused: protocol %04x' % (d[0] << 8 | d[1]))
        elif code == 9: self.send(proto, 10, ident, self.magic + d[4:])
        elif code == 10: say('echo answered: magic number %s, %r' % (d[:4].hex(), bytes(d[4:])))

    def login(self, proto, p):
        n = p[2] << 8 | p[3]; d = p[4:n]
        if proto == PAP and p[0] == 1:
            user, rest = d[1:1 + d[0]], d[1 + d[0]:]
            ok = (user, rest[1:1 + rest[0]]) == (self.a.user.encode(), self.a.password.encode())
        elif proto == CHAP and p[0] == 2:
            user, h = d[1 + d[0]:], hashlib.md5(bytes((p[1],)) + self.a.password.encode() + self.challenge).digest()
            ok = p[1] == 77 and d[1:1 + d[0]] == h and user == self.a.user.encode()
        else: return
        say('%s: login of %s %s' % (NAMES[proto], user.decode('latin-1'), 'ok' if ok else 'wrong'))
        ok = ok and not self.a.refuse
        self.send(proto, (2 if ok else 3) if proto == PAP else (3 if ok else 4), p[1], b'\0' if proto == PAP else b'')
        if ok and self.phase == 'login': self.network()
        elif not ok: self.refused = True; say('login refused')

    def frame(self, f):
        if len(f) < 4 or fcs16(f) != 0xf0b8: say('dropped: %d bytes' % len(f)); return
        f = f[:-2]
        if f[:2] == b'\xff\x03': f = f[2:]
        proto, f = (f[0], f[1:]) if f[0] & 1 else (f[0] << 8 | f[1], f[2:])
        if proto in (LCP, IPCP) and self.phase != 'ended': self.control(proto, f)
        elif proto in (PAP, CHAP) and len(f) >= 4: self.login(proto, f)
        elif proto == IP and self.phase == 'up':
            r = echo(f, self.me)
            if r:
                self.s.sendall(ppp(IP, r, self.accm)); self.replies += 1
                say('echo reply %d to %s' % (self.replies, socket.inet_ntoa(f[12:16])))
                if self.a.end and self.replies == self.a.count: say('LCP: Terminate-Request sent'); self.send(LCP, 5, 99)
        else: say('dropped: protocol %04x, %d bytes' % (proto, len(f)))

    def slip_frame(self, f):
        r = echo(f.replace(b'\xdb\xdc', b'\xc0').replace(b'\xdb\xdd', b'\xdb'), self.me)
        if r:
            self.s.sendall(slip(r)); self.replies += 1
            say('echo reply %d to %s' % (self.replies, socket.inet_ntoa(r[16:20])))
            if self.replies >= self.a.count: self.over = time.time() + 2

def unescaped(f):
    out, it = bytearray(), iter(f)
    for c in it:
        if c == 0x7d:
            c = next(it, None)
            if c is None: return b''              # an aborted frame
            c ^= 0x20
        out.append(c)
    return bytes(out)

class Modem:
    """Hayes commands: feed() takes what came in and gives back what is for the far end"""
    def __init__(self, a, s):
        self.a, self.s = a, s
        self.results, self.line = list(a.result), b''
        self.online = self.hung = False
        self.tail, self.last, self.gap = b'', time.time(), 0

    def answer(self, text): say('modem: %s' % text); self.s.sendall(b'\r\n' + text.encode() + b'\r\n')

    def feed(self, d):
        now = time.time()
        if self.online:                             # the escape: +++ with nothing before it; tick() sees nothing behind it
            if not self.tail: self.gap = now - self.last
            self.tail = (self.tail + d)[-4:] if self.tail or self.gap >= 0.8 else b''
            if not b'+++'.startswith(self.tail): self.tail = b''
            self.last = now
            return d
        for c in d:
            self.s.sendall(bytes((c,)))             # the echo
            if c != 13: self.line += bytes((c,)); continue
            cmd, self.line = self.line.strip().decode('latin-1'), b''
            if not cmd: continue
            say('modem: got %s' % cmd)
            if cmd.upper().startswith('ATD'):
                r = self.results.pop(0) if self.results else 'CONNECT 57600'
                self.answer(r); self.online = r.startswith('CONNECT')
                self.last = now
            elif cmd.upper().startswith('ATH'): self.answer('OK'); self.hung = True
            elif cmd.upper().startswith('AT'): self.answer('OK')
            else: self.answer('ERROR')
        return b''

    def tick(self):
        if self.online and self.tail == b'+++' and time.time() - self.last >= 0.8:
            say('modem: +++ after %.1f s of silence' % self.gap)
            self.online, self.tail = False, b''; self.answer('OK')

def main(argv=None, s=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('port'); ap.add_argument('--mode', choices=('ppp', 'slip'), default='ppp')
    ap.add_argument('--auth', choices=('none', 'pap', 'chap'), default='none')
    ap.add_argument('--user', default=''); ap.add_argument('--password', default='')
    ap.add_argument('--refuse', action='store_true'); ap.add_argument('--end', action='store_true')
    ap.add_argument('--give', default='192.0.2.10'); ap.add_argument('--peer', default='192.0.2.1')
    ap.add_argument('--dns', action='append', default=[])
    ap.add_argument('--count', type=int, default=3); ap.add_argument('--wait', type=float, default=600)
    ap.add_argument('--modem', action='store_true'); ap.add_argument('--login', action='store_true')
    ap.add_argument('--result', action='append', default=[])
    a = ap.parse_args(argv)
    _, h, p = a.port.split(':')
    s = s or socket.create_connection((h, int(p)), timeout=5)
    modem, asked = Modem(a, s) if a.modem else None, None
    peer, buf, end = Peer(a, s), bytearray(), time.time() + a.wait
    mark = b'\x7e' if a.mode == 'ppp' else b'\xc0'
    while time.time() < end and (not modem.hung if modem else peer.over is None or time.time() < peer.over):
        if modem: modem.tick()
        if a.login and not asked and (not modem or modem.online): asked = ['login: ']; s.sendall(b'\r\nfar end\r\n\r\nlogin: ')
        if a.mode == 'ppp': peer.tick()
        r, _, _ = select.select([s], [], [], 0.2)
        if not r: continue
        d = s.recv(65536)
        if not d: break
        if modem: d = modem.feed(d)
        buf += d
        while asked and len(asked) < 4 and b'\r' in buf:       # the prompts' answers, then the frames
            i = buf.index(13); asked.append(bytes(buf[:i])); del buf[:i + 1]
            if len(asked) == 2: s.sendall(b'\r\nPassword: ')
            else:
                ok = asked[1:] == [a.user.encode(), a.password.encode()]
                say('text login of %s %s' % (asked[1].decode('latin-1'), 'ok' if ok else 'wrong')); asked.append(ok)
                s.sendall(b'\r\nwelcome\r\n' if ok else b'\r\nLogin incorrect\r\n')
        while mark in buf:
            i = buf.index(mark); f = bytes(buf[:i]); del buf[:i + 1]
            if f and a.mode == 'ppp': peer.frame(unescaped(f))
            elif f: peer.slip_frame(f)
    say('echo replies %d, %s' % (peer.replies, 'the link was ended' if peer.phase == 'ended' else 'the link was not ended'))
    if modem and not modem.hung: say('modem: not told to hang up'); return 1
    if a.refuse: return 0 if peer.refused and peer.phase == 'ended' else 1
    return 0 if peer.replies >= a.count and (a.mode == 'slip' or peer.phase == 'ended') else 1

if __name__ == '__main__': sys.exit(main())
