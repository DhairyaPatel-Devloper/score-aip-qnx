#!/usr/bin/env python3
"""kernel_trace.py - what the QNX kernel's own trace says about score-aip.

The QNX run captures a kernel trace with tracelogger while score-aip serves a
perception client (safety) and planner clients (QM), and prints it with
traceprinter. score-aip inserts its own user events into that trace
(core/aip_core.h, AIP_TR_*): a request arrived from client pid/tid, a job
started, a job finished, a deadline unblock pulse came in.

This tool reads the traceprinter text and checks, from kernel timestamps alone:

  * each safety request: how long its client thread was blocked (from the
    kernel's SEND/REPLY-blocked event to its READY event), and how long the
    model ran;
  * interference: which other threads ran on the CPU while a safety request
    was being served (preemptions);
  * placement: which CPUs the QM worker threads ran on (the -Q cpu= runmask);
  * CPU time per CPU and per role over the capture window.

It writes kernel_trace.md and kernel_trace.svg (a timeline) and prints a
RESULT line for results.txt.

usage: tools/kernel_trace.py kernel_trace.txt[.gz] [--out DIR] [--results FILE]
SPDX-License-Identifier: Apache-2.0
"""
import argparse
import gzip
import math
import os
import re
import sys

# score-aip user event codes, offset from _NTO_TRACE_USERFIRST (core/aip_core.h)
TR_ID, TR_SUBMIT, TR_START, TR_DONE, TR_CANCEL, TR_PARTIAL, TR_RECV, TR_UNBLOCK = range(8)
DOMAIN_SAFETY, DOMAIN_QM = 1, 2

LINE = re.compile(r'^t:0x([0-9a-fA-F]+)\s+CPU:\s*(\d+)\s+([A-Z_]+)\s*:\s*([A-Za-z_0-9]+)(.*)$')
CONT = re.compile(r'^\s+([A-Za-z_][\w()]*)\s*:\s*(.*?)\s*$')
HDR = re.compile(r'^\s*(TRACE_[A-Z_]+)::\s*(.*?)\s*$')
FIELD = re.compile(r'\b(pid|tid|ppid|prio|priority|name):\s*("[^"]*"|\S+)')
STATES = ('THSEND', 'THREPLY', 'THREADY', 'THRUNNING', 'THRECEIVE')


def num(s):
    s = s.strip().rstrip(',')
    return int(s, 16) if s.lower().startswith('0x') else int(s)


class Event:
    __slots__ = ('t', 'cpu', 'cls', 'ev', 'rest', 'f')

    def __init__(self, t, cpu, cls, ev, rest):
        self.t, self.cpu, self.cls, self.ev, self.rest = t, cpu, cls, ev, rest
        self.f = {}
        for k, v in FIELD.findall(rest):
            self.f[k] = v.strip('"')


def read_lines(path):
    if path.endswith('.gz'):
        with gzip.open(path, 'rt', errors='replace') as fh:
            yield from fh
    else:
        with open(path, errors='replace') as fh:
            yield from fh


def parse(lines):
    """Header dict and events, with 32-bit timestamps unwrapped to cycles."""
    hdr, events = {}, []
    hi, last = 0, None
    for raw in lines:
        line = raw.rstrip('\n')
        m = LINE.match(line)
        if m:
            t32 = int(m.group(1), 16) & 0xffffffff if len(m.group(1)) <= 8 else None
            if t32 is None:                       # a 64-bit timestamp: use as is
                t = int(m.group(1), 16)
            else:
                if last is not None and t32 < last and last - t32 > 0x80000000:
                    hi += 1 << 32
                last = t32
                t = hi + t32
            events.append(Event(t, int(m.group(2)), m.group(3), m.group(4), m.group(5)))
            continue
        m = CONT.match(line)
        if m and events:
            events[-1].f.setdefault(m.group(1), m.group(2).strip('"'))
            continue
        m = HDR.match(line)
        if m:
            hdr[m.group(1)] = m.group(2)
    return hdr, events


def pct(values, p):
    """Nearest-rank percentile; None for no values."""
    if not values:
        return None
    v = sorted(values)
    k = max(1, math.ceil(p / 100.0 * len(v)))
    return v[k - 1]


class Analysis:
    def __init__(self, hdr, events):
        self.hdr, self.events = hdr, events
        self.cps = float(hdr.get('TRACE_CYCLES_PER_SEC', '0') or 0) or 1e9
        self.ncpu = int(hdr.get('TRACE_CPU_NUM', '0') or 0) or (1 + max((e.cpu for e in events), default=0))
        self.t0 = events[0].t if events else 0
        self.t1 = events[-1].t if events else 0
        self.names = {}            # pid -> process name
        self.tnames = {}           # (pid, tid) -> thread name
        self.segments = []         # (cpu, pid, tid, t0, t1)
        self.states = {}           # (pid, tid) -> [(t, state)]
        self.ours = []             # (t, cpu, kind, a, b, text, emitter)
        self.base, self.svc_pid, self.qm_cpus, self.version = 0, None, None, None
        self._scan()
        self._jobs()

    def us(self, cycles):
        return cycles * 1e6 / self.cps

    def _scan(self):
        running = {}
        user = []
        for e in self.events:
            if 'NAME' in e.ev and 'pid' in e.f and 'name' in e.f:
                try:
                    pid = int(e.f['pid'])
                except ValueError:
                    continue
                if 'tid' in e.f and 'THREAD' in e.ev:
                    self.tnames[(pid, int(e.f['tid']))] = e.f['name']
                else:
                    self.names[pid] = e.f['name']
            if e.cls == 'THREAD' and 'pid' in e.f and 'tid' in e.f:
                key = (int(e.f['pid']), int(e.f['tid']))
                if e.ev in STATES:
                    self.states.setdefault(key, []).append((e.t, e.ev))
                if e.ev == 'THRUNNING':
                    prev = running.get(e.cpu)
                    if prev and prev[0] != key:
                        self.segments.append((e.cpu, prev[0][0], prev[0][1], prev[1], e.t))
                    if not prev or prev[0] != key:
                        running[e.cpu] = (key, e.t)
            elif e.cls == 'USREVENT':
                m = re.match(r':?\s*(\d+)', e.rest)
                if not m:
                    continue
                code = int(m.group(1))
                s = re.search(r'STR:"(.*)"', e.rest)
                d = re.search(r'd0:\s*(0x[0-9a-fA-F]+|\d+)\s*,?\s*d1:\s*(0x[0-9a-fA-F]+|\d+)', e.rest)
                emitter = running.get(e.cpu, (None, 0))[0]
                user.append((e.t, e.cpu, code, num(d.group(1)) if d else 0, num(d.group(2)) if d else 0,
                             s.group(1) if s else None, emitter))
        for cpu, (key, t) in running.items():
            self.segments.append((cpu, key[0], key[1], t, self.t1))
        # the identity event says which codes are ours and which process emits them
        for t, cpu, code, a, b, text, em in user:
            if text and text.startswith('score-aip') and 'trace=' in text:
                m = re.search(r'base=(-?\d+)', text)
                self.base = int(m.group(1)) if m else 0
                m = re.search(r'pid=(\d+)', text)
                self.svc_pid = int(m.group(1)) if m else (em[0] if em else None)
                m = re.search(r'qm_cpus=0x([0-9a-fA-F]+)', text)
                self.qm_cpus = int(m.group(1), 16) if m else None
                self.version = text.split()[1] if len(text.split()) > 1 else None
                break
        svc = {self.svc_pid} if self.svc_pid is not None else \
            {p for p, n in self.names.items() if 'score-aip' in n}
        self.svc_pids = svc
        for t, cpu, code, a, b, text, em in user:
            kind = code - self.base
            if 0 <= kind <= TR_UNBLOCK and em is not None and (not svc or em[0] in svc):
                self.ours.append((t, cpu, kind, a, b, text, em))

    def _jobs(self):
        domain, last_recv, open_jobs = {}, {}, {}
        self.jobs, self.unblocks, self.clients = [], [], set()
        for t, cpu, kind, a, b, text, em in self.ours:
            if kind == TR_SUBMIT:
                domain[a] = b
            elif kind == TR_RECV:
                last_recv[em] = (t, a, b)
                self.clients.add(a)
            elif kind == TR_START:
                open_jobs[em] = {'session': a, 'start': t, 'cpu': cpu, 'thread': em,
                                 'recv': last_recv.pop(em, None), 'stopped': False,
                                 'domain': domain.get(a)}
            elif kind in (TR_CANCEL, TR_PARTIAL):
                if em in open_jobs:
                    open_jobs[em]['stopped'] = True
            elif kind == TR_DONE:
                j = open_jobs.pop(em, None)
                if j and j['session'] == a:
                    j['end'], j['lat_us'] = t, b
                    if j['domain'] is None:      # submitted before the window: inline means safety
                        j['domain'] = DOMAIN_SAFETY if j['recv'] else DOMAIN_QM
                    self.jobs.append(j)
            elif kind == TR_UNBLOCK:
                self.unblocks.append((t, a, b))
        self.safety = [j for j in self.jobs if j['domain'] == DOMAIN_SAFETY]
        self.qm = [j for j in self.jobs if j['domain'] == DOMAIN_QM]
        self.safety_threads = {j['thread'] for j in self.safety}
        self.qm_threads = {j['thread'] for j in self.qm}
        for j in self.safety:
            self._client_times(j)
            self._interference(j)

    def _client_times(self, j):
        j['blocked'] = j['wait'] = None
        if not j['recv']:
            return
        tr, cpid, ctid = j['recv']
        st = self.states.get((cpid, ctid), [])
        block = next((t for t, s in reversed(st) if t <= tr and s in ('THSEND', 'THREPLY')), None)
        ready = next((t for t, s in st if t >= j['end'] and s in ('THREADY', 'THRUNNING')), None)
        if block is not None:
            j['wait'] = self.us(j['start'] - block)
            if ready is not None:
                j['blocked'] = self.us(ready - block)

    def _interference(self, j):
        """Who ran on the job's CPU while its thread was not running."""
        s0, s1, th = j['start'], j['end'], j['thread']
        ran = 0
        others = {}
        for cpu, pid, tid, a, b in self.segments:
            lo, hi = max(a, s0), min(b, s1)
            if hi <= lo:
                continue
            if (pid, tid) == th:
                ran += hi - lo
            elif cpu == j['cpu']:
                others[(pid, tid)] = others.get((pid, tid), 0) + (hi - lo)
        j['not_running_us'] = max(0.0, self.us((s1 - s0) - ran))
        j['preemptors'] = {k: self.us(v) for k, v in others.items()}

    def role(self, pid, tid):
        if (pid, tid) in self.safety_threads:
            return 'safety'
        if (pid, tid) in self.qm_threads:
            return 'qm'
        if pid in self.svc_pids:
            return 'score-aip'
        if pid in self.clients:
            return 'client'
        if pid == 1 and tid <= self.ncpu:
            return 'idle'
        return 'other'

    def label(self, pid, tid):
        name = self.tnames.get((pid, tid)) or os.path.basename(self.names.get(pid, '')) or 'pid %d' % pid
        return '%s (pid %d tid %d)' % (name, pid, tid)

    def cpu_share(self):
        win = max(1, self.t1 - self.t0)
        share = {}
        for cpu, pid, tid, a, b in self.segments:
            r = self.role(pid, tid)
            share.setdefault(cpu, {}).setdefault(r, 0)
            share[cpu][r] += b - a
        return {cpu: {r: 100.0 * v / win for r, v in d.items()} for cpu, d in share.items()}

    def qm_placement(self):
        cpus = set()
        for cpu, pid, tid, a, b in self.segments:
            if (pid, tid) in self.qm_threads and b > a:
                cpus.add(cpu)
        return cpus

    def summary(self):
        model = [self.us(j['end'] - j['start']) for j in self.safety]
        blocked = [j['blocked'] for j in self.safety if j['blocked'] is not None]
        wait = [j['wait'] for j in self.safety if j['wait'] is not None]
        pre = [j for j in self.safety if j['not_running_us'] > 1.0]
        worst = max(pre, key=lambda j: j['not_running_us'], default=None)
        return {
            'window_ms': self.us(self.t1 - self.t0) / 1000.0,
            'events': len(self.events), 'ours': len(self.ours),
            'safety_jobs': len(self.safety), 'qm_jobs': len(self.qm),
            'preempted': len(pre), 'worst': worst,
            'model': model, 'blocked': blocked, 'wait': wait,
            'qm_cpus': sorted(self.qm_placement()),
            'unblocks': len(self.unblocks), 'unblock_stopped': sum(1 for u in self.unblocks if u[2]),
        }


def fmt(v, nd=1):
    return '-' if v is None else ('%.*f' % (nd, v))


def result_line(a, s):
    return ('RESULT os=qnx demo=kernel_trace safety_jobs=%d preempted=%d qm_jobs=%d qm_cpus=%s '
            'blocked_p50_us=%s blocked_p99_us=%s model_p50_us=%s model_p99_us=%s unblocks=%d window_ms=%.1f'
            % (s['safety_jobs'], s['preempted'], s['qm_jobs'],
               ','.join(map(str, s['qm_cpus'])) or 'none',
               fmt(pct(s['blocked'], 50)), fmt(pct(s['blocked'], 99)),
               fmt(pct(s['model'], 50)), fmt(pct(s['model'], 99)), s['unblocks'], s['window_ms']))


def markdown(a, s, src):
    out = ['# What the QNX kernel trace shows', '',
           'Source: `%s` (traceprinter output of a tracelogger capture). '
           'Window %.1f ms on %d CPUs, %d kernel events, %d of them inserted by score-aip%s.'
           % (os.path.basename(src), s['window_ms'], a.ncpu, s['events'], s['ours'],
              ' %s' % a.version if a.version else ''), '',
           'Every number below comes from kernel timestamps: the clock the kernel stamps '
           'on each scheduling and message event, converted at %.0f cycles per second.' % a.cps, '']
    if not s['ours']:
        out += ['No score-aip events were found in this trace. Check that the service ran during the '
                'capture and that `scoreai status` was called inside the window (it emits the identity event).']
        return '\n'.join(out) + '\n'
    out += ['## Safety requests (perception)', '',
            '%d requests served inline at the client\'s priority. Times in microseconds.' % s['safety_jobs'], '',
            '| Measured by the kernel | p50 | p99 | max |', '|---|---|---|---|']
    for name, vals in (('Client blocked: send to reply', s['blocked']),
                       ('Model running (start to done)', s['model']),
                       ('Send to model start', s['wait'])):
        out.append('| %s | %s | %s | %s |' % (name, fmt(pct(vals, 50)), fmt(pct(vals, 99)),
                                             fmt(max(vals) if vals else None)))
    out.append('')
    if s['safety_jobs']:
        if s['preempted'] == 0:
            out.append('**No preemption:** while each safety request was being served, no other thread '
                       'ran in place of its server thread.')
        else:
            w = s['worst']
            who = ', '.join('%s %.1f us' % (a.label(*k), v) for k, v in
                            sorted(w['preemptors'].items(), key=lambda kv: -kv[1])[:3]) or 'unknown'
            out.append('**Preempted:** %d of %d safety requests lost the CPU for a while; the worst lost '
                       '%.1f us (%s).' % (s['preempted'], s['safety_jobs'], w['not_running_us'], who))
        out.append('')
    out += ['## Where the LLM ran', '']
    if s['qm_jobs']:
        out.append('%d planner (QM) job%s ran on worker thread%s %s, on CPU %s.'
                   % (s['qm_jobs'], '' if s['qm_jobs'] == 1 else 's', '' if len(a.qm_threads) == 1 else 's',
                      ', '.join('tid %d' % t for _, t in sorted(a.qm_threads)),
                      ', '.join(map(str, s['qm_cpus'])) or '?'))
        if a.qm_cpus:
            allowed = [c for c in range(64) if a.qm_cpus >> c & 1]
            ok = set(s['qm_cpus']) <= set(allowed)
            out.append('The service confined them to CPU %s (`-Q cpu=`, a ThreadCtl runmask): %s.'
                       % (', '.join(map(str, allowed)), 'the kernel kept them there' if ok
                          else 'they ran elsewhere too'))
    else:
        out.append('No QM job finished inside the window.')
    out += ['', '## CPU time by role over the window', '',
            '| CPU | safety request threads | QM workers | other score-aip | clients | idle | other |',
            '|---|---|---|---|---|---|---|']
    share = a.cpu_share()
    for cpu in sorted(share):
        d = share[cpu]
        out.append('| %d | %s | %s | %s | %s | %s | %s |' % (
            cpu, *('%.1f%%' % d.get(r, 0.0) for r in ('safety', 'qm', 'score-aip', 'client', 'idle', 'other'))))
    out += ['', '## Deadlines', '',
            'Deadline unblock pulses in the window: %d (%d stopped a running job).'
            % (s['unblocks'], s['unblock_stopped']), '',
            'The timeline is in kernel_trace.svg. Open the `.kev` file in the QNX Momentics IDE '
            '(System Profiler) for every event.', '']
    return '\n'.join(out)


COLORS = {'safety': '#c62828', 'qm': '#1565c0', 'score-aip': '#8e24aa', 'client': '#2e7d32',
          'idle': '#eeeeee', 'other': '#9e9e9e'}


def svg(a, s, zoom_ms=20.0):
    """Two panels: the whole window, and a zoom around a safety request."""
    W, lane, gap, left = 980, 26, 10, 70
    panels = [(a.t0, a.t1, 'whole capture, %.1f ms' % s['window_ms'])]
    if a.safety:
        j = a.safety[len(a.safety) // 2]
        half = zoom_ms / 2 * a.cps / 1000.0
        mid = (j['start'] + j['end']) / 2
        panels.append((max(a.t0, mid - half), min(a.t1, mid + half), 'zoom: %.0f ms around one perception request'
                       % zoom_ms))
    h_panel = 30 + a.ncpu * (lane + 6) + 20
    H = 40 + len(panels) * (h_panel + gap) + 40
    o = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" font-family="sans-serif" '
         'font-size="12">' % (W, H),
         '<rect width="100%" height="100%" fill="white"/>',
         '<text x="10" y="22" font-size="15" font-weight="bold">score-aip in the QNX kernel trace</text>']
    y = 40
    for (p0, p1, title) in panels:
        span = max(1, p1 - p0)
        sx = lambda t: left + (t - p0) * (W - left - 10) / span
        o.append('<text x="10" y="%d">%s</text>' % (y + 14, title))
        for cpu in range(a.ncpu):
            ly = y + 24 + cpu * (lane + 6)
            o.append('<text x="10" y="%d">CPU %d</text>' % (ly + 17, cpu))
            o.append('<rect x="%d" y="%d" width="%d" height="%d" fill="#fafafa" stroke="#ddd"/>'
                     % (left, ly, W - left - 10, lane))
            for c, pid, tid, t0, t1 in a.segments:
                if c != cpu or t1 <= p0 or t0 >= p1:
                    continue
                r = a.role(pid, tid)
                if r == 'idle':
                    continue
                x0, x1 = sx(max(t0, p0)), sx(min(t1, p1))
                o.append('<rect x="%.2f" y="%d" width="%.2f" height="%d" fill="%s"/>'
                         % (x0, ly + 3, max(0.4, x1 - x0), lane - 6, COLORS[r]))
            for j in a.safety:
                if j['cpu'] == cpu and p0 <= j['start'] <= p1:
                    o.append('<path d="M%.2f %d l-4 -7 h8 z" fill="#c62828"/>' % (sx(j['start']), ly))
        y += h_panel + gap
    lx = 10
    for r, label in (('safety', 'safety request thread'), ('qm', 'QM (LLM) worker'), ('score-aip', 'other score-aip'),
                     ('client', 'client'), ('other', 'other process')):
        o.append('<rect x="%d" y="%d" width="12" height="12" fill="%s"/><text x="%d" y="%d">%s</text>'
                 % (lx, y + 4, COLORS[r], lx + 16, y + 14, label))
        lx += 30 + 7 * len(label)
    o.append('<text x="%d" y="%d">▼ perception request starts</text>' % (lx, y + 14))
    o.append('</svg>')
    return '\n'.join(o) + '\n'


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('trace', help='traceprinter output (.txt or .txt.gz)')
    ap.add_argument('--out', help='directory for kernel_trace.md and kernel_trace.svg')
    ap.add_argument('--results', help='append the RESULT line to this file')
    ap.add_argument('--zoom-ms', type=float, default=20.0)
    args = ap.parse_args(argv)
    hdr, events = parse(read_lines(args.trace))
    if not events:
        print('kernel_trace: no events in %s' % args.trace, file=sys.stderr)
        return 1
    a = Analysis(hdr, events)
    s = a.summary()
    line = result_line(a, s)
    if args.out:
        os.makedirs(args.out, exist_ok=True)
        with open(os.path.join(args.out, 'kernel_trace.md'), 'w', encoding='utf-8') as fh:
            fh.write(markdown(a, s, args.trace))
        with open(os.path.join(args.out, 'kernel_trace.svg'), 'w', encoding='utf-8') as fh:
            fh.write(svg(a, s, args.zoom_ms))
    if args.results:
        with open(args.results, 'a') as fh:
            fh.write(line + '\n')
    print(line)
    return 0


if __name__ == '__main__':
    sys.exit(main())
