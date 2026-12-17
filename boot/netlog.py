#!/usr/bin/env python3
"""netlog.py: receives the network console of a development build (docs/diagnostics.md "Network console"): the
Kickstart extension sends its RAM log, its crash records and the status overlay's counters as UDP broadcasts to
port 6810 through a DaynaPORT (cart/scsi.c netlog_tick). Prints the text as it comes, stores it, decodes the crash
records as reports.py --crash does, and reports gaps: frames missing (their numbers), log bytes the machine's ring
lost before they went out, crash records not received whole.

  python3 boot/netlog.py [--port 6810] [--out FILE] [--report FILE] [--crash-dir DIR] [--counters] [--secs N] [--quiet]
      UDP on this host's port (the same network as the BlueSCSI's Wi-Fi)
  python3 boot/netlog.py --frames HOST:PORT ...
      raw Ethernet frames, one a datagram, as qemu's -netdev dgram sends them (test netlog); the Ethernet,
      IPv4 and UDP headers and both checksums are checked here

Record after the UDP header (big-endian longs): its kind, frame number from 0 (one count for all kinds), boot count,
three longs of the kind, then its data:
  'ALOG' ring position of the text's first byte, ticks that found the SCSI bus held, bytes lost before this frame;
         the text
  'ACRS' crash record number (from 1 at each start), this piece's offset, the record's length; the piece. The record:
         entry number (0: not written to the disk), text bytes, dump bytes, 0; the text of the Crash report.txt slot
         up to "== End ==" (CR line ends), the dump of the Crash report.bin slot up to its bytes used
  'ACNT' ring position, ticks the bus was held, ring bytes lost; 8 longs: frames (50 Hz), VIA1 ticks, ticks lost,
         renders, render VIA clocks, trapped custom-chip writes, floppy lamp, SCSI commands << 3 | last ID; shown as
         the status overlay shows them (cart/vecs.c ovl_draw), per second between two records
A frame number 0, or another boot count, starts a new boot. --out gets the text (a line "==== netlog: boot N ===="
before each boot after the first); a crash record whole is printed (unless --quiet) and with --crash-dir stored as
crash-<n>-<number>.txt (n: the n-th boot received; its text as reports.py shows it, then the dump records decoded) and .bin (the dump);
--counters prints the counters on stderr; --report a JSON summary at the end (Ctrl-C, SIGTERM or --secs). Stdlib
and reports.py (beside this file) only."""
import argparse, json, os, signal, socket, struct, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import reports as RP

PORT = 6810
REC = struct.Struct('>4sIIIII')
CNT = struct.Struct('>8I')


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


def crash_text(rec):
    """(entry number, text as reports.py shows a slot, dump bytes, decoded dump lines, record tags) of a whole crash
    record"""
    entry, tn, dn, _ = struct.unpack('>4I', rec[:16])
    text, dump = rec[16:16 + tn], rec[16 + tn:16 + tn + dn]
    recs = RP.records(dump) if dump[:4] == b'CRSD' else []
    return entry, RP.text(text), dump, [RP.show_dump(t, d) for t, d in recs], [t for t, d in recs]


def overlay(a, b):
    """the status overlay's line (cart/vecs.c ovl_draw) from two counter records a, b (b later)"""
    x = (b[0] - a[0]) & 0xFFFFFFFF or 1
    n = (b[3] - a[3]) & 0xFFFFFFFF
    v = {'secs': x / 50, 'ticks': ((b[1] - a[1]) & 0xFFFFFFFF) * 50 // x, 'lost_ticks': ((b[2] - a[2]) & 0xFFFFFFFF) * 50 // x, 'renders': n * 50 // x,
         'render_us': ((b[4] - a[4]) & 0xFFFFFFFF) // n * 1307 >> 10 if n else 0,
         'traps': ((b[5] - a[5]) & 0xFFFFFFFF) * 50 // x,
         'df': (b[6] >> 8) - 1 if b[6] else None, 'track': b[6] & 255 if b[6] else None,
         'scsi': b[7] & 7 if b[7] != a[7] else None, 'scsi_cmds': ((b[7] >> 3) - (a[7] >> 3)) & 0x1FFFFFFF}
    s = lambda k: '-' if v[k] is None else str(v[k])
    v['line'] = 'Lost ticks %d  Render %d/s %d us  Traps %d/s  DF%s %s  SCSI %s (%d commands)' % (
        v['lost_ticks'], v['renders'], v['render_us'], v['traps'], s('df'), s('track'), s('scsi'), v['scsi_cmds'])
    return v


class Log:
    def __init__(self, out=None, quiet=False, crash_dir=None, counters=False):
        self.out = open(out, 'ab') if out else None
        self.quiet, self.crash_dir, self.show_counters = quiet, crash_dir, counters
        self.boots, self.frames, self.bytes, self.lines = 0, 0, 0, 0
        self.gaps, self.lost, self.bad, self.held = [], 0, [], 0
        self.boot = self.seq = self.pos = None
        self.first_pos = None
        self.mac = self.ip = None                       # --frames: the sender's MAC and IPv4 address
        self.kinds = {'ALOG': 0, 'ACRS': 0, 'ACNT': 0}
        self.pieces, self.incomplete = {}, []           # number: {'total': n, 'got': {offset: bytes}}, of this boot
        self.crashes, self.last_crash = [], 0           # whole records; the last record number of this boot
        self.cnt, self.cnt_n, self.cnt_last, self.cnt_max = None, 0, None, {}
        if crash_dir: os.makedirs(crash_dir, exist_ok=True)

    def note(self, text):
        print('[netlog] ' + text, file=sys.stderr, flush=True)

    def end_boot(self):
        """crash records of the boot that ends not received whole"""
        for n, p in sorted(self.pieces.items()):
            self.incomplete.append({'start': self.boots, 'boot': self.boot, 'number': n, 'total': p['total'],
                                    'got': sum(len(x) for x in p['got'].values())})
        self.pieces, self.last_crash = {}, 0

    def crash(self, boot, num, off, total, data):
        key, last = num, self.last_crash
        if num > last + 1:
            self.bad.append('boot %d: crash records %d-%d not received' % (boot, last + 1, num - 1))
            self.note('crash records %d-%d of boot %d not received' % (last + 1, num - 1, boot))
        self.last_crash = max(last, num)
        p = self.pieces.setdefault(key, {'total': total, 'got': {}})
        if p['total'] != total or off + len(data) > total:
            self.bad.append('boot %d crash record %d: piece at %d (%d bytes) of %d, %d before' % (boot, num, off, len(data), total, p['total'])); return
        p['got'][off] = data
        rec, k = b'', 0
        while k in p['got'] and k < total:
            rec += p['got'][k]; k += len(p['got'][k]) or total
        if len(rec) != total: return
        del self.pieces[key]
        entry, text, dump, lines, tags = crash_text(rec)
        title = text.split('\n', 1)[0]
        ev = next((l for l in text.split('\n') if l.startswith(('Exception:', 'Alert:', 'Interrupt stack'))), '')
        c = {'start': self.boots, 'boot': boot, 'number': num, 'entry': entry, 'text_bytes': len(text), 'dump_bytes': len(dump),
             'records': tags, 'title': title, 'event': ev}
        self.crashes.append(c)
        self.note('crash record %d of boot %d whole: entry %d, %s' % (num, boot, entry, ev or title))
        show = '---- crash record %d of boot %d (entry %d)\n%s%s' % (num, boot, entry, text, ''.join(l + '\n' for l in lines))
        if self.crash_dir:
            base = os.path.join(self.crash_dir, 'crash-%d-%d' % (self.boots, num))
            with open(base + '.txt', 'w') as f: f.write(text + ''.join(l + '\n' for l in lines))
            with open(base + '.bin', 'wb') as f: f.write(dump)
            c['file'] = base + '.txt'
        if not self.quiet:
            sys.stdout.write(show); sys.stdout.flush()

    def counters(self, boot, v):
        self.cnt_n += 1
        if self.cnt and self.cnt[0] == boot:
            o = overlay(self.cnt[1], v)
            self.cnt_last = o
            for k in ('ticks', 'lost_ticks', 'renders', 'render_us', 'traps', 'scsi_cmds'):
                self.cnt_max[k] = max(self.cnt_max.get(k, 0), o[k])
            if o['scsi'] is not None: self.cnt_max.setdefault('scsi_ids', set()).add(o['scsi'])
            if self.show_counters: self.note(o['line'])
        self.cnt = (boot, v)

    def take(self, data, src=''):
        kind = data[:4].decode('latin-1')
        if len(data) < REC.size or kind not in self.kinds or (kind == 'ACNT' and len(data) != REC.size + CNT.size):
            self.bad.append('%s: not a record (%d bytes)' % (src, len(data))); return
        _, seq, boot, pos, held, lost = REC.unpack(data[:REC.size])
        text = data[REC.size:]
        if self.boot is None or seq == 0 or boot != self.boot or seq < self.seq:
            if self.boot is not None:
                self.end_boot()
                if self.out: self.out.write(b'\n==== netlog: boot %d ====\n' % boot)
                self.note('new boot %d (frame %d)' % (boot, seq))
            self.boots += 1
            self.boot, self.seq, self.pos = boot, seq, None
            if seq:
                self.gaps.append({'boot': boot, 'from': 0, 'to': seq - 1}); self.note('gap: frames 0-%d missing' % (seq - 1))
        elif seq != self.seq:
            self.gaps.append({'boot': boot, 'from': self.seq, 'to': seq - 1})
            self.note('gap: frames %d-%d missing (boot %d)' % (self.seq, seq - 1, boot))
        self.kinds[kind] += 1
        self.frames += 1
        if kind != 'ALOG':
            self.seq = seq + 1
            if kind == 'ACRS': self.crash(boot, pos, held, lost, text)
            else: self.counters(boot, CNT.unpack(text))
            return
        if self.first_pos is None: self.first_pos = pos
        if lost:
            self.lost += lost; self.note('%d log bytes lost in the ring before frame %d' % (lost, seq))
        if self.pos is not None and pos != self.pos + lost and seq == self.seq:
            self.note('text position %d, %d expected (frame %d)' % (pos, self.pos + lost, seq))
            self.bad.append('frame %d: position %d, %d expected' % (seq, pos, self.pos + lost))
        self.seq, self.pos, self.held = seq + 1, pos + len(text), held
        self.bytes += len(text); self.lines += text.count(b'\n')
        if self.out: self.out.write(text); self.out.flush()
        if not self.quiet:
            sys.stdout.write(text.decode('latin-1')); sys.stdout.flush()

    def report(self):
        mx = dict(self.cnt_max)
        if 'scsi_ids' in mx: mx['scsi_ids'] = sorted(mx['scsi_ids'])
        return {'boots': self.boots, 'frames': self.frames, 'kinds': self.kinds, 'bytes': self.bytes, 'lines': self.lines,
                'gaps': self.gaps, 'lost': self.lost, 'held': self.held, 'bad': self.bad,
                'first_pos': self.first_pos, 'next_frame': self.seq, 'next_pos': self.pos, 'mac': self.mac, 'ip': self.ip,
                'crashes': self.crashes, 'crash_incomplete': self.incomplete,
                'counters': {'records': self.cnt_n, 'last': self.cnt_last, 'max': mx}}


def main():
    ap = argparse.ArgumentParser(description='Receives the network console (the RAM log as UDP broadcasts).')
    ap.add_argument('--port', type=int, default=PORT, help='UDP port (6810)')
    ap.add_argument('--frames', metavar='HOST:PORT', help='raw Ethernet frames as datagrams (qemu -netdev dgram)')
    ap.add_argument('--out', help='append the text to this file')
    ap.add_argument('--report', help='JSON summary at the end')
    ap.add_argument('--crash-dir', help='store each crash record received whole in this folder')
    ap.add_argument('--counters', action='store_true', help='print the status overlay\'s counters on stderr each second')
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
    log = Log(a.out, a.quiet, a.crash_dir, a.counters)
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
    log.end_boot()
    r = log.report()
    log.note('%d frames, %d lines, %d bytes; %d crash records whole, %d not; %d counter records; %d gaps, %d bytes lost in the ring, %d not taken' % (
        r['frames'], r['lines'], r['bytes'], len(r['crashes']), len(r['crash_incomplete']), r['counters']['records'],
        len(r['gaps']), r['lost'], len(r['bad'])))
    if a.report:
        with open(a.report, 'w') as f: json.dump(r, f, indent=1)
    if log.out: log.out.close()
    return 0


if __name__ == '__main__':
    sys.exit(main())
