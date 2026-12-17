#!/usr/bin/env python3
"""netlog.py: receives the network console of a development build (docs/diagnostics.md "Network console"): the
Kickstart extension sends its RAM log as UDP broadcasts to port 6810 through a DaynaPORT (cart/scsi.c
netlog_tick). Prints the text as it comes, stores it, and reports gaps: frames missing (their numbers) and log
bytes the machine's ring lost before they went out.

  python3 boot/netlog.py [--port 6810] [--out FILE] [--report FILE] [--secs N] [--quiet]
      UDP on this host's port (the same network as the BlueSCSI's Wi-Fi)
  python3 boot/netlog.py --frames HOST:PORT ...
      raw Ethernet frames, one a datagram, as qemu's -netdev dgram sends them (test netlog); the Ethernet,
      IPv4 and UDP headers and both checksums are checked here

Record after the UDP header (big-endian longs): 'ALOG', frame number from 0, boot count, ring position of the
text's first byte, ticks that found the SCSI bus held, bytes lost before this frame; then the text. A frame number
0, or another boot count, starts a new boot. --out gets the text (a line "==== netlog: boot N ====" before each
boot after the first); --report a JSON summary at the end (Ctrl-C, SIGTERM or --secs). Stdlib only."""
import argparse, json, signal, socket, struct, sys, time

PORT = 6810
REC = struct.Struct('>4sIIIII')


def csum(data):
    """RFC 1071: ones' complement of the ones'-complement sum of 16-bit words"""
    if len(data) & 1: data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16: s = (s & 0xFFFF) + (s >> 16)
    return ~s & 0xFFFF


def udp_of_frame(f, port):
    """the UDP payload of an Ethernet frame to port, or (None, problem); every header field the sender sets is checked"""
    if len(f) < 42: return None, 'short frame (%d bytes)' % len(f)
    if f[12:14] != b'\x08\x00': return None, None                 # not IPv4: another sender's frame
    ip = f[14:34]
    if ip[0] != 0x45: return None, 'IPv4 version/length byte %02x' % ip[0]
    tot = struct.unpack('>H', ip[2:4])[0]
    if ip[9] != 17: return None, None                               # not UDP
    if tot < 28 or 14 + tot > len(f): return None, 'IPv4 total length %d in a frame of %d' % (tot, len(f))
    if csum(ip): return None, 'IPv4 header checksum'
    u = f[34:14 + tot]
    sp, dp, ulen, uck = struct.unpack('>HHHH', u[:8])
    if dp != port: return None, None
    if ulen != len(u): return None, 'UDP length %d, IPv4 says %d' % (ulen, len(u))
    if uck and csum(ip[12:20] + struct.pack('>BBH', 0, 17, ulen) + u): return None, 'UDP checksum'
    if not uck: return None, 'UDP checksum 0 (none sent)'
    if f[0:6] != b'\xff' * 6 or ip[16:20] != b'\xff' * 4: return None, 'not a broadcast'
    if sp != port: return None, 'UDP source port %d' % sp
    return u[8:], None


class Log:
    def __init__(self, out=None, quiet=False):
        self.out = open(out, 'ab') if out else None
        self.quiet = quiet
        self.boots, self.frames, self.bytes, self.lines = 0, 0, 0, 0
        self.gaps, self.lost, self.bad, self.held = [], 0, [], 0
        self.boot = self.seq = self.pos = None
        self.first_pos = None
        self.mac = self.ip = None                       # --frames: the sender's MAC and IPv4 address

    def note(self, text):
        print('[netlog] ' + text, file=sys.stderr, flush=True)

    def take(self, data, src=''):
        if len(data) < REC.size or data[:4] != b'ALOG':
            self.bad.append('%s: not a record (%d bytes)' % (src, len(data))); return
        _, seq, boot, pos, held, lost = REC.unpack(data[:REC.size])
        text = data[REC.size:]
        if self.boot is None or seq == 0 or boot != self.boot or seq < self.seq:
            if self.boot is not None:
                if self.out: self.out.write(b'\n==== netlog: boot %d ====\n' % boot)
                self.note('new boot %d (frame %d)' % (boot, seq))
            self.boots += 1
            self.boot, self.seq, self.pos = boot, seq, None
            if self.first_pos is None: self.first_pos = pos
            if seq:
                self.gaps.append({'boot': boot, 'from': 0, 'to': seq - 1}); self.note('gap: frames 0-%d missing' % (seq - 1))
        elif seq != self.seq:
            self.gaps.append({'boot': boot, 'from': self.seq, 'to': seq - 1})
            self.note('gap: frames %d-%d missing (boot %d)' % (self.seq, seq - 1, boot))
        if lost:
            self.lost += lost; self.note('%d log bytes lost in the ring before frame %d' % (lost, seq))
        if self.pos is not None and pos != self.pos + lost and seq == self.seq:
            self.note('text position %d, %d expected (frame %d)' % (pos, self.pos + lost, seq))
            self.bad.append('frame %d: position %d, %d expected' % (seq, pos, self.pos + lost))
        self.seq, self.pos, self.held = seq + 1, pos + len(text), held
        self.frames += 1; self.bytes += len(text); self.lines += text.count(b'\n')
        if self.out: self.out.write(text); self.out.flush()
        if not self.quiet:
            sys.stdout.write(text.decode('latin-1')); sys.stdout.flush()

    def report(self):
        return {'boots': self.boots, 'frames': self.frames, 'bytes': self.bytes, 'lines': self.lines,
                'gaps': self.gaps, 'lost': self.lost, 'held': self.held, 'bad': self.bad,
                'first_pos': self.first_pos, 'next_frame': self.seq, 'next_pos': self.pos, 'mac': self.mac, 'ip': self.ip}


def main():
    ap = argparse.ArgumentParser(description='Receives the network console (the RAM log as UDP broadcasts).')
    ap.add_argument('--port', type=int, default=PORT, help='UDP port (6810)')
    ap.add_argument('--frames', metavar='HOST:PORT', help='raw Ethernet frames as datagrams (qemu -netdev dgram)')
    ap.add_argument('--out', help='append the text to this file')
    ap.add_argument('--report', help='JSON summary at the end')
    ap.add_argument('--secs', type=float, help='stop after this many seconds')
    ap.add_argument('--quiet', action='store_true', help='do not print the text')
    a = ap.parse_args()
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if a.frames:
        host, _, port = a.frames.rpartition(':')
        s.bind((host or '127.0.0.1', int(port)))
    else:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        s.bind(('', a.port))
    s.settimeout(0.25)
    log = Log(a.out, a.quiet)
    stop = []
    signal.signal(signal.SIGTERM, lambda *x: stop.append(1))
    end = time.time() + a.secs if a.secs else None
    try:
        while not stop and (end is None or time.time() < end):
            try: data, src = s.recvfrom(65536)
            except socket.timeout: continue
            if a.frames:
                frame = data
                data, problem = udp_of_frame(frame, a.port)
                if problem: log.bad.append(problem); log.note('frame not taken: ' + problem)
                if data is None: continue
                log.mac, log.ip = ':'.join('%02x' % b for b in frame[6:12]), '.'.join(str(b) for b in frame[26:30])
            log.take(data, '%s:%d' % src)
    except KeyboardInterrupt:
        pass
    r = log.report()
    log.note('%d frames, %d lines, %d bytes; %d gaps, %d bytes lost in the ring, %d not taken' % (
        r['frames'], r['lines'], r['bytes'], len(r['gaps']), r['lost'], len(r['bad'])))
    if a.report:
        with open(a.report, 'w') as f: json.dump(r, f, indent=1)
    if log.out: log.out.close()
    return 0


if __name__ == '__main__':
    sys.exit(main())
