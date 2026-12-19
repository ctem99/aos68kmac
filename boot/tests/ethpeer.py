"""ethpeer.py: the other side of the network tests (tests/run.py macether, daynaport).

Frames: raw Ethernet frames as datagrams of qemu's -netdev dgram, to and from net/ethtest.c on the Amiga, which sends
the data of a frame 'E' back, counts frames 'B' and carries out single commands (Peer). Net: a host with DHCP, HTTP and an
echo server on the same wire, for AmiTCP."""
import random, socket, struct, threading, time

ETHERTYPE = 0x88B5
HOST = bytes.fromhex('02000000fe01')
GROUP = bytes.fromhex('01005e010203')


class Peer:
    def __init__(self):
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        self.s.bind(('127.0.0.1', 0))
        t = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        t.bind(('127.0.0.1', 0))
        self.to = t.getsockname()
        t.close()
        self.rnd, self.mac = random.Random(8), None

    def netdev(self):
        """the options of qemu's netdev type dgram that join it to this socket"""
        return ('dgram,local.type=inet,local.host=127.0.0.1,local.port=%d,remote.type=inet,remote.host=127.0.0.1,remote.port=%d'
                % (self.to[1], self.s.getsockname()[1]))

    def send(self, data, dst=None):
        data = data + bytes(max(0, 46 - len(data)))
        self.s.sendto((dst or self.mac) + HOST + struct.pack('>H', ETHERTYPE) + data, self.to)
        return data

    def receive(self, timeout):
        """the data of the next frame for this end, None after timeout seconds"""
        end = time.time() + timeout
        while time.time() < end:
            self.s.settimeout(max(0.01, end - time.time()))
            try: f = self.s.recv(4096)
            except (socket.timeout, ConnectionRefusedError): continue
            if f[:6] == HOST and f[12:14] == struct.pack('>H', ETHERTYPE):
                if self.mac and f[6:12] != self.mac: raise ValueError('a frame from %s, not from the station address' % f[6:12].hex(':'))
                return f[14:]
        return None

    def echo(self, n, window=8, sizes=(5, 1500)):
        """n frames of random data and lengths, window under way: (bytes one way, seconds); ValueError for one that is
        missing, comes twice or comes back changed"""
        wait, nxt, total, t0 = {}, 0, 0, time.time()
        while nxt < n or wait:
            while nxt < n and len(wait) < window:
                size = sizes[nxt % len(sizes)] if nxt < len(sizes) else self.rnd.randint(min(sizes), max(sizes))
                wait[nxt] = self.send(b'E' + struct.pack('>I', nxt) + self.rnd.randbytes(size - 5))
                total += size; nxt += 1
            d = self.receive(10)
            if d is None: raise ValueError('frames %s of %d did not come back' % (sorted(wait)[:5], n))
            k = struct.unpack('>I', d[1:5])[0] if d[:1] == b'E' else None
            if k not in wait: raise ValueError('a frame that was not waited for (%s)' % d[:8].hex())
            if wait.pop(k) != d: raise ValueError('frame %d came back changed' % k)
        return total, time.time() - t0

    def command(self, op, data=b'', timeout=20):
        """a command of ethtest.c: (frames counted as B, the driver's statistics, its result)"""
        self.send(op + data)
        d = self.receive(timeout)
        if d is None or d[:1] != op: raise ValueError('no answer to the command %s (%s)' % (op.decode(), d and d[:8].hex()))
        v = struct.unpack('>I7II', d[4:40])
        return v[0], dict(zip(('received', 'sent', 'bad', 'overruns', 'unused', 'unknown', 'reconfigurations'), v[1:8])), v[8]

    def burst(self, n, size=200):
        for k in range(n): self.send(b'B' + struct.pack('>I', k) + bytes(size - 5))

    def quiet(self, dst):
        """a frame to that address is not answered"""
        self.send(b'E' + struct.pack('>I', 0xFFFFFFFF) + b'x' * 60, dst)
        return self.receive(1.5) is None

    def close(self):
        self.s.close()


def checksum(b):
    if len(b) & 1: b += b'\0'
    n = sum(struct.unpack('>%dH' % (len(b) // 2), b))
    while n >> 16: n = (n & 0xFFFF) + (n >> 16)
    return ~n & 0xFFFF


class Net:
    """An IPv4 host on the network of a Peer: ARP, a DHCP server with one lease, and a TCP server: port 80 answers a GET
    with data and closes, port 7 sends back what comes. Every checksum that comes is checked (bad counts the wrong ones);
    each lose-th frame in both directions is thrown away, so the stacks have to send again. dhcp False: no answer to DHCP.

    qemu's user network is not used for this: on this Mac its TCP (libslirp 4.9.8) ends a connection with a FIN right after
    the first data of the host."""
    IP, LEASE = bytes([10, 0, 2, 2]), bytes([10, 0, 2, 15])
    MSS = 1460

    def __init__(self, data, lose=0, dhcp=True):
        self.p, self.data, self.lose, self.dhcp = Peer(), data, lose, dhcp
        self.conns, self.n, self.bad, self.lost, self.again, self.frames = {}, 0, 0, 0, 0, 0
        self.requests, self.run, self.id = 0, True, 0
        self.error = None
        self.t = threading.Thread(target=self._loop, daemon=True)
        self.t.start()

    def netdev(self): return self.p.netdev()

    def close(self):
        self.run = False
        self.t.join(5)
        self.p.close()

    def _drop(self):
        self.n += 1
        if self.lose and self.n % self.lose == 0: self.lost += 1; return True
        return False

    def _frame(self, dst, typ, data):
        if not self._drop(): self.p.s.sendto(dst + HOST + struct.pack('>H', typ) + data + bytes(max(0, 46 - len(data))), self.p.to)

    def _ip(self, mac, dst, proto, data):
        self.id = self.id + 1 & 0xFFFF
        h = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(data), self.id, 0, 64, proto, 0, self.IP, dst)
        self._frame(mac, 0x0800, h[:10] + struct.pack('>H', checksum(h)) + h[12:] + data)

    def _loop(self):
        try:
            while self.run:
                self.p.s.settimeout(0.02)
                try: f = self.p.s.recv(4096)
                except (socket.timeout, ConnectionRefusedError): f = b''
                now = time.time()
                if len(f) >= 34:
                    self.frames += 1
                    if not self._drop(): self._take(f, now)
                for c in list(self.conns.values()):
                    if c['una'] != c['nxt'] and now - c['time'] > 0.5:
                        c['nxt'], c['time'] = c['una'], now      # nothing acknowledged in time: again from there
                        self.again += 1
                        self._push(c, now)
        except Exception as e: self.error = e

    def _take(self, f, now):
        typ, d = f[12:14], f[14:]
        if typ == b'\x08\x06':
            if d[6:8] == b'\0\1' and d[24:28] == self.IP:
                self._frame(f[6:12], 0x0806, d[:6] + b'\0\2' + HOST + self.IP + d[8:18])
            return
        if typ != b'\x08\0' or d[0] != 0x45: return
        n = struct.unpack('>H', d[2:4])[0]
        src, dst, b = d[12:16], d[16:20], d[20:n]
        pseudo = src + dst + struct.pack('>BBH', 0, d[9], len(b))
        if n > len(d) or checksum(d[:20]) or ((d[9] == 6 or b[6:8] != b'\0\0') and checksum(pseudo + b)): self.bad += 1; return
        if d[9] == 17 and b[2:4] == b'\0C' and self.dhcp: self._dhcp(f[6:12], b[8:])
        if d[9] == 6 and dst == self.IP: self._tcp(f[6:12], src, b, now)

    def _dhcp(self, mac, q):
        o, opt = 240, {}
        while o < len(q) and q[o] != 255:
            if q[o]: opt[q[o]] = q[o + 2:o + 2 + q[o + 1]]; o += 2 + q[o + 1]
            else: o += 1
        kind = {1: 2, 3: 5}.get(opt.get(53, b'\0')[0])
        if not kind: return
        r = (struct.pack('>BBBB', 2, 1, 6, 0) + q[4:8] + bytes(8) + self.LEASE + self.IP + bytes(4) + mac + bytes(10 + 192) + bytes.fromhex('63825363')
             + bytes([53, 1, kind, 54, 4]) + self.IP + bytes([51, 4]) + struct.pack('>I', 86400) + bytes([1, 4, 255, 255, 255, 0, 3, 4]) + self.IP + b'\xff')
        r += bytes(max(0, 300 - len(r)))
        u = struct.pack('>HHHH', 67, 68, 8 + len(r), 0)
        self._ip(b'\xff' * 6, b'\xff' * 4, 17, u + r)

    def _seg(self, c, flags, seq, data=b'', opt=b''):
        h = struct.pack('>HHIIBBHHH', c['port'], c['peer'], seq & 0xFFFFFFFF, c['rcv'] & 0xFFFFFFFF, (20 + len(opt)) // 4 << 4, flags, 16384, 0, 0) + opt
        k = checksum(self.IP + c['ip'] + struct.pack('>BBH', 0, 6, len(h) + len(data)) + h + data)
        self._ip(c['mac'], c['ip'], 6, h[:16] + struct.pack('>H', k) + h[18:] + data)

    def _push(self, c, now):
        """what the window takes from nxt on; the FIN has the place of one byte behind the data"""
        while c['open']:
            off = c['nxt'] - c['first']
            k = min(self.MSS, len(c['out']) - off, c['una'] + c['win'] - c['nxt'])
            if k <= 0: break
            if c['una'] == c['nxt']: c['time'] = now
            self._seg(c, 0x18, c['nxt'], bytes(c['out'][off:off + k]))
            c['nxt'] += k
        if c['open'] and c['end'] and c['nxt'] == c['first'] + len(c['out']):
            self._seg(c, 0x11, c['nxt']); c['nxt'] += 1
            c['time'] = now

    def _tcp(self, mac, ip, b, now):
        sport, port, seq, ack, hl, flags, win = struct.unpack('>HHIIBBH', b[:16])
        data, key = b[(hl >> 4) * 4:], (ip, sport, port)
        c = self.conns.get(key)
        if flags & 2:
            if port not in (80, 7): return
            if not c or c['irs'] != seq:
                self.requests += 1
                c = dict(mac=mac, ip=ip, peer=sport, port=port, irs=seq, rcv=seq + 1, first=0x1001, una=0x1000, nxt=0x1001, win=win, out=bytearray(),
                         req=b'', open=False, end=False, time=now, dup=0)
                self.conns[key] = c
            self._seg(c, 0x12, 0x1000, opt=struct.pack('>BBH', 2, 4, self.MSS))
            return
        if not c: return
        if flags & 4: del self.conns[key]; return
        if flags & 16:
            c['win'] = win
            if c['una'] < ack <= max(c['nxt'], c['una'] + 1):
                c['una'], c['time'], c['dup'], c['open'] = ack, now, 0, True
            elif ack == c['una'] != c['nxt'] and not data:
                c['dup'] += 1
                if c['dup'] == 3: c['nxt'] = c['una']; self.again += 1
        fin = flags & 1
        if data or fin:
            if seq == c['rcv'] & 0xFFFFFFFF:
                c['rcv'] += len(data) + (1 if fin else 0)
                if port == 7: c['out'] += data
                else:
                    c['req'] += data
                    if b'\r\n\r\n' in c['req'] and not c['end']:
                        c['out'] += b'HTTP/1.0 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: %d\r\n\r\n' % len(self.data) + self.data
                        c['end'] = True
                if fin: c['end'] = True
            self._seg(c, 0x10, c['nxt'])
        self._push(c, now)
