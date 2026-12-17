#!/usr/bin/env python3
"""serlink_peer.py HOST:PORT --to HOST:PORT [--ip A.B.C.D] [--mac M] [--amiga-ip A.B.C.D] [--amiga-mac M] [--other-ip A.B.C.D]
[--wait S] [--report FILE]: the far end of the serial link over Wi-Fi (cart/scsi.c serlink_tick, docs/serial-midi.md
"Serial link over Wi-Fi") against bench/serlink, for test seriallink. Raw Ethernet frames, one a UDP datagram, as qemu's
-netdev dgram carries them: received on HOST:PORT, sent to --to. It plays the host --ip/--mac (the peer the Amiga has in
its settings):
  - ARP: a request for --amiga-ip every second until the answer comes (RFC 826: the reply from --amiga-mac, to us);
  - every frame of the link from the Amiga (its other frames, the network console's, are counted and left) checked: Ethernet from --amiga-mac, IPv4 from --amiga-ip (header checksum,
    protocol 17), UDP port 6811 both ways with its checksum, 'ASLK' and frame numbers from 0 without a gap; the frames
    before the Amiga took one of ours broadcast (Ethernet and IPv4), the later ones to our MAC and address;
  - waits up to --wait seconds for "SLGO\n"; sends 32768 bytes (LCG seed 7: s = s * 1103515245 + 12345, byte = s >> 16)
    in frames of 512 bytes, the first one as broadcasts, with a frame number skipped (the Amiga counts 1 lost), a frame
    sent twice (1 dropped), a frame from --other-ip (not taken: not the peer) and one with a wrong UDP checksum (1 not
    taken) among them; compares the 32768 bytes that come back (LCG seed 3); 100 rounds: 8 random bytes out, the same 8
    back, each round timed; "PAULA\n", then 32 bytes (LCG seed 9) out and back; "SLEND\n", answered "SLOK\n" when
    everything so far was right, else "SLBAD\n".
Prints one line per step (PASS/FAIL ...); --report gets a JSON summary. Exit status 0 when every step passed."""
import argparse, json, os, random, socket, struct, sys, time

PORT = 6811
MAGIC = b'ASLK'


def csum(data):
    """RFC 1071: ones' complement of the ones'-complement sum of 16-bit words"""
    if len(data) & 1: data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16: s = (s & 0xFFFF) + (s >> 16)
    return ~s & 0xFFFF


def lcg(n, s):
    out = bytearray(n)
    for i in range(n):
        s = (s * 1103515245 + 12345) & 0xFFFFFFFF
        out[i] = (s >> 16) & 0xFF
    return bytes(out)


def mac(s): return bytes(int(x, 16) for x in s.split(':'))
def ip4(s): return socket.inet_aton(s)


def udp_frame(dmac, smac, sip, dip, payload, ident=0, bad_ck=False):
    u = struct.pack('>HHHH', PORT, PORT, 8 + len(payload), 0) + payload
    ck = csum(sip + dip + struct.pack('>BBH', 0, 17, len(u)) + u) or 0xFFFF
    if bad_ck: ck ^= 0x5A5A
    u = u[:6] + struct.pack('>H', ck) + u[8:]
    h = bytearray(struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(u), ident & 0xFFFF, 0, 64, 17, 0, sip, dip))
    h[10:12] = struct.pack('>H', csum(bytes(h)))
    return dmac + smac + b'\x08\x00' + bytes(h) + u


class Peer:
    def __init__(self, a):
        self.a = a
        h, p = a.sock.rsplit(':', 1)
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); self.s.bind((h, int(p)))
        th, tp = a.to.rsplit(':', 1); self.to = (th, int(tp))
        self.mac, self.ip, self.amac, self.aip = mac(a.mac), ip4(a.ip), mac(a.amiga_mac), ip4(a.amiga_ip)
        self.stream = bytearray()                  # bytes from the Amiga not consumed yet
        self.fails, self.lines = [], []
        self.rseq = None                           # next frame number expected
        self.frames_in = self.frames_out = self.other = 0
        self.bcast = self.ucast = 0
        self.taken_by_amiga = False                # one of our link frames sent (the Amiga may have learned us)
        self.unicast_after_bcast_err = 0
        self.arp_ok = False
        self.arp_sent = 0
        self.seq = 0

    def say(self, ok, what):
        line = ('PASS ' if ok else 'FAIL ') + what
        print(line, flush=True); self.lines.append(line)
        if not ok: self.fails.append(what)
        return ok

    def send(self, f):
        self.s.sendto(f, self.to)

    def arp_request(self):
        arp = struct.pack('>HHBBH', 1, 0x0800, 6, 4, 1) + self.mac + self.ip + b'\0' * 6 + self.aip
        self.send(b'\xff' * 6 + self.mac + b'\x08\x06' + arp); self.arp_sent += 1

    def frame_in(self, f):
        if len(f) < 14 or f[6:12] != self.amac: return            # not the Amiga's (our own, another sender)
        if f[12:14] == b'\x08\x06':
            a = f[14:42]
            ok = (len(a) == 28 and a[:8] == struct.pack('>HHBBH', 1, 0x0800, 6, 4, 2) and a[8:14] == self.amac and
                  a[14:18] == self.aip and a[18:24] == self.mac and a[24:28] == self.ip and f[0:6] == self.mac)
            if not self.arp_ok: self.say(ok, 'ARP reply from the Amiga (%s)' % a.hex())
            self.arp_ok = self.arp_ok or ok
            return
        if f[12:14] != b'\x08\x00' or len(f) < 42 or f[23] != 17 or f[36:38] != struct.pack('>H', PORT):
            self.other += 1; return                                  # not the link (the network console's broadcasts to 6810)
        ip = f[14:34]
        if ip[0] != 0x45 or csum(ip): return self.say(False, 'IPv4 header %s' % ip.hex())
        tot = struct.unpack('>H', ip[2:4])[0]
        if 14 + tot > len(f) or tot < 36: return self.say(False, 'IPv4 total length %d in %d bytes' % (tot, len(f)))
        u = f[34:14 + tot]
        sp, dp, ulen, uck = struct.unpack('>HHHH', u[:8])
        if sp != PORT or ulen != len(u): return self.say(False, 'UDP source port %d, length %d of %d' % (sp, ulen, len(u)))
        if not uck or csum(ip[12:20] + struct.pack('>BBH', 0, 17, ulen) + u): return self.say(False, 'UDP checksum %04x' % uck)
        if ip[12:16] != self.aip: return self.say(False, 'IPv4 source %s' % socket.inet_ntoa(ip[12:16]))
        if u[8:12] != MAGIC: return self.say(False, 'marker %r' % u[8:12])
        seq = struct.unpack('>I', u[12:16])[0]
        if self.rseq is not None and seq != self.rseq: self.say(False, 'frame number %d, expected %d' % (seq, self.rseq))
        if self.rseq is None and seq != 0: self.say(False, 'first frame number %d' % seq)
        self.rseq = seq + 1
        bc = f[0:6] == b'\xff' * 6 and ip[16:20] == b'\xff' * 4
        uc = f[0:6] == self.mac and ip[16:20] == self.ip
        if bc: self.bcast += 1
        elif uc: self.ucast += 1
        else: self.say(False, 'frame to %s, %s' % (f[0:6].hex(), socket.inet_ntoa(ip[16:20])))
        if bc and (self.ucast or self.taken_by_amiga and self.frames_out > 4):
            self.unicast_after_bcast_err += 1
        if uc and not self.taken_by_amiga: self.say(False, 'a frame to us before we sent one')
        self.frames_in += 1
        self.stream += u[16:]

    def pump(self, until, one=False):
        """frames in until the time until (one: until the first frame)"""
        while True:
            left = until - time.time()
            if left <= 0: return
            self.s.settimeout(min(left, 0.05))
            try: f, _ = self.s.recvfrom(4096)
            except socket.timeout: continue
            self.frame_in(f)
            if one: return

    def take(self, n, timeout):
        end = time.time() + timeout
        last_arp = 0
        while len(self.stream) < n and time.time() < end:
            if not self.arp_ok and time.time() - last_arp >= 1: self.arp_request(); last_arp = time.time()
            self.pump(min(end, time.time() + 0.05), one=True)
        d = bytes(self.stream[:n]); del self.stream[:n]
        return d

    def link(self, payload, bcast=False, src=None, bad=False, seq=None):
        dm = b'\xff' * 6 if bcast else self.amac
        di = b'\xff' * 4 if bcast else self.aip
        s = self.seq if seq is None else seq
        self.send(udp_frame(dm, self.mac, src or self.ip, di, MAGIC + struct.pack('>I', s) + payload, s, bad))
        if seq is None: self.seq += 1
        self.frames_out += 1
        self.taken_by_amiga = True

    def run(self):
        a = self.a
        go = self.take(5, a.wait)
        if not self.say(go == b'SLGO\n', 'SLGO from the Amiga (%r)' % go): return
        self.say(self.bcast >= 1 and not self.ucast, 'the first frames broadcast (%d broadcast, %d to us)' % (self.bcast, self.ucast))
        data = lcg(32768, 7)
        k = 0
        for i in range(64):
            p = data[i * 512:(i + 1) * 512]
            if i == 10: self.seq += 1                                          # a number skipped: 1 lost
            if i == 40: self.link(p, seq=self.seq, bad=True)                   # wrong UDP checksum: not taken
            self.link(p, bcast=(i == 0))
            if i == 20: self.link(p, seq=self.seq - 1)                         # sent twice: 1 dropped
            if i == 30: self.link(b'\xee' * 512, src=ip4(a.other_ip), seq=self.seq)   # another host: not taken
            self.pump(time.time() + 0.003)
        back = self.take(32768, 120)
        self.say(back == lcg(32768, 3), '32768 bytes from the Amiga equal (LCG seed 3; %d bytes)' % len(back))
        rnd, rtt = random.Random(17), []
        for r in range(100):
            p = bytes(rnd.randrange(256) for _ in range(8))
            t0 = time.time(); self.link(p)
            got = self.take(8, 10)
            rtt.append((time.time() - t0) * 1000)
            if got != p: self.say(False, 'echo round %d: %r for %r' % (r + 1, got, p)); break
        else: self.say(True, '100 echo rounds of 8 bytes')
        self.rtt = sorted(rtt)
        ps = self.take(6, 60)
        if self.say(ps == b'PAULA\n', "PAULA from Paula's serial port (%r)" % ps):
            p = lcg(32, 9); self.link(p)
            self.say(self.take(32, 30) == p, "32 bytes through Paula's serial port and back")
        end = self.take(6, 60)
        self.say(end == b'SLEND\n', 'SLEND (%r)' % end)
        self.say(self.arp_ok, 'ARP answered (%d requests)' % self.arp_sent)
        self.say(self.ucast > 0 and not self.unicast_after_bcast_err, 'frames to us after ours came: %d, broadcast after that %d' % (self.ucast, self.unicast_after_bcast_err))
        self.link(b'SLOK\n' if not self.fails else b'SLBAD\n')
        self.pump(time.time() + 2)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('sock'); ap.add_argument('--to', required=True)
    ap.add_argument('--ip', default='169.254.10.20'); ap.add_argument('--mac', default='02:00:00:00:00:01')
    ap.add_argument('--amiga-ip', default='169.254.77.4'); ap.add_argument('--amiga-mac', default='02:00:00:4e:4c:04')
    ap.add_argument('--other-ip', default='169.254.10.99')
    ap.add_argument('--wait', type=float, default=400); ap.add_argument('--report')
    a = ap.parse_args()
    p = Peer(a)
    p.rtt = []
    try: p.run()
    except Exception as e: p.say(False, 'peer stopped: %r' % e)
    r = {'fails': p.fails, 'lines': p.lines, 'frames_in': p.frames_in, 'frames_out': p.frames_out, 'broadcast': p.bcast,
         'to_us': p.ucast, 'other': p.other, 'arp': p.arp_ok, 'arp_requests': p.arp_sent,
         'rtt_ms': {'min': p.rtt[0], 'median': p.rtt[len(p.rtt) // 2], 'max': p.rtt[-1]} if p.rtt else None}
    print('frames in %d, out %d, other frames from the Amiga %d; echo round trip %s' % (p.frames_in, p.frames_out, p.other, r['rtt_ms']), flush=True)
    if a.report:
        with open(a.report, 'w') as f: json.dump(r, f, indent=1)
    return 1 if p.fails else 0


sys.exit(main())
