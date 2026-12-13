#!/usr/bin/env python3
"""Tests for tools/kernel_trace.py on a synthetic traceprinter capture.

tests/data/kernel_trace_sample.txt follows the format in the QNX 8.0 System
Analysis Toolkit guide (THRUNNING/THREPLY/THREADY lines with pid and tid,
USREVENT lines with d0/d1 or STR), at 1 GHz so that one cycle is one ns. It
holds two perception requests (one preempted by io-sock for 5 us), one
planner job on the QM worker on CPU 1, the identity event and an unblock.
SPDX-License-Identifier: Apache-2.0
"""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'tools'))
import kernel_trace as kt  # noqa: E402

SAMPLE = os.path.join(HERE, 'data', 'kernel_trace_sample.txt')


class KernelTrace(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        hdr, events = kt.parse(kt.read_lines(SAMPLE))
        cls.a = kt.Analysis(hdr, events)
        cls.s = cls.a.summary()

    def test_header_and_identity(self):
        self.assertEqual(self.a.cps, 1e9)
        self.assertEqual(self.a.ncpu, 2)
        self.assertEqual(self.a.base, 0)
        self.assertEqual(self.a.svc_pid, 20)
        self.assertEqual(self.a.qm_cpus, 0x2)
        self.assertEqual(self.a.version, '0.4.0')
        self.assertEqual(self.a.names[40], 'proc/boot/io-sock')

    def test_jobs_split_by_domain(self):
        self.assertEqual(self.s['safety_jobs'], 2)
        self.assertEqual(self.s['qm_jobs'], 1)
        self.assertEqual(self.a.qm_threads, {(20, 5)})
        self.assertEqual(self.a.safety_threads, {(20, 3), (20, 4)})

    def test_kernel_times(self):
        first, second = self.a.safety
        self.assertAlmostEqual(self.a.us(first['end'] - first['start']), 80.0, places=3)
        self.assertAlmostEqual(first['blocked'], 80.08, places=3)      # THREPLY 0x3100 .. THREADY
        self.assertAlmostEqual(first['wait'], 0.064, places=3)
        self.assertAlmostEqual(second['blocked'], 65.552, places=3)

    def test_interference(self):
        first, second = self.a.safety
        self.assertEqual(first['not_running_us'], 0.0)
        self.assertAlmostEqual(second['not_running_us'], 5.0, places=3)
        self.assertEqual(list(second['preemptors']), [(40, 1)])
        self.assertEqual(self.s['preempted'], 1)

    def test_placement_and_unblock(self):
        self.assertEqual(self.s['qm_cpus'], [1])
        self.assertEqual(self.s['unblocks'], 1)
        self.assertEqual(self.s['unblock_stopped'], 1)

    def test_unwrap_32bit_timestamps(self):
        lines = ['TRACE_CYCLES_PER_SEC:: 1000000000',
                 't:0xfffffff0 CPU:00 THREAD  :THRUNNING     pid:1 tid:1',
                 't:0x00000010 CPU:00 THREAD  :THRUNNING     pid:2 tid:1']
        _, ev = kt.parse(lines)
        self.assertEqual(ev[1].t - ev[0].t, 0x20)

    def test_other_users_events_are_ignored(self):
        """A user event with our codes from another process is not ours."""
        with open(SAMPLE) as fh:
            lines = fh.read().splitlines()
        lines.append('t:0x00050000 CPU:01 THREAD  :THRUNNING     pid:40 tid:1')
        lines.append('t:0x00050010 CPU:01 USREVENT:EVENT:2, d0:0x00000004 d1:0x00000000')
        a = kt.Analysis(*kt.parse(lines))
        self.assertEqual(len(a.ours), len(self.a.ours))

    def test_outputs(self):
        with tempfile.TemporaryDirectory() as d:
            res = os.path.join(d, 'results.txt')
            self.assertEqual(kt.main([SAMPLE, '--out', d, '--results', res]), 0)
            with open(os.path.join(d, 'kernel_trace.md'), encoding='utf-8') as fh:
                md = fh.read()
            self.assertIn('the kernel kept them there', md)
            self.assertIn('io-sock (pid 40 tid 1)', md)
            with open(os.path.join(d, 'kernel_trace.svg'), encoding='utf-8') as fh:
                svg = fh.read()
            self.assertTrue(svg.startswith('<svg') and svg.rstrip().endswith('</svg>'))
            with open(res) as fh:
                line = fh.read().strip()
            self.assertTrue(line.startswith('RESULT os=qnx demo=kernel_trace safety_jobs=2 preempted=1 qm_jobs=1 '
                                            'qm_cpus=1'))


if __name__ == '__main__':
    unittest.main(verbosity=1)
