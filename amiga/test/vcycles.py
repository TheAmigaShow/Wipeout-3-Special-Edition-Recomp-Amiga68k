#!/usr/bin/env python3
"""vamos with a cycle count printed at each DateStamp() call, for speed figures that
do not depend on how busy the PC is. Usage: vcycles.py <vamos arguments>"""
import sys
import amitools.vamos.machine.runtime as rt
from amitools.vamos.lib.DosLibrary import DosLibrary as D
rts = []; init = rt.Runtime.__init__
def i(self, *a, **k): init(self, *a, **k); rts.append(self)
rt.Runtime.__init__ = i
last = [0, 0]; ds = D.DateStamp
def d(self, ctx, ds_ptr):
    t = sum(r.cycles_run for r in rts); last[1] += 1
    if last[1] < 5: print('STAMP %d: %.1f million cycles since the last' % (last[1], (t - last[0]) / 1e6), file=sys.stderr, flush=True)
    last[0] = t; return ds(self, ctx, ds_ptr)
D.DateStamp = d
from amitools.tools.vamos import main
sys.argv = ['vamos'] + sys.argv[1:]
sys.exit(main())
