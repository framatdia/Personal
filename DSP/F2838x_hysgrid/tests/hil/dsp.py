"""Cliente del servidor de depuracion (tests/dss/dbg_server.js)."""
import socket, struct, subprocess, time, os
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
DSS = r'C:\ti\ccs1281\ccs\ccs_base\scripting\bin\dss.bat'

class Dsp:
    def __init__(self, port=5599, cores=('cpu1', 'cpu2', 'cm')):
        self.p = subprocess.Popen([DSS, os.path.join(ROOT, 'tests', 'dss', 'dbg_server.js'), str(port)],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL)
        for _ in range(120):
            try:
                self.s = socket.create_connection(('127.0.0.1', port), 2); break
            except OSError:
                time.sleep(0.25)
        else:
            raise RuntimeError('el servidor de depuracion no arranca')
        self.s.settimeout(30); self.f = self.s.makefile('rw', encoding='latin-1', newline='\n')
        self.cores = []
        for c in cores:
            self.cmd('open ' + c); self.cores.append(c)
            self.cmd('sym %s %s' % (c, os.path.join(ROOT, 'build', 'out', c, c + '.out').replace('\\', '/')))
    def cmd(self, l):
        self.f.write(l + '\n'); self.f.flush()
        r = self.f.readline().strip()
        if not r.startswith('OK'): raise RuntimeError('%s -> %s' % (l, r))
        return r[3:]
    def ev(self, core, e): return self.cmd('ev %s %s' % (core, e))
    @staticmethod
    def num(t):
        t = t.split(' ')[0].split('(')[0].rstrip("'")
        try: return int(t, 0)
        except ValueError: return float(t)
    def rd(self, core, e): return self.num(self.ev(core, e))
    def many(self, core, exprs): return {e: self.rd(core, e) for e in exprs}
    def wr(self, core, e, v): self.ev(core, '%s = %s' % (e, v))
    def floats(self, core, addr, n):
        w = [int(x, 16) & 0xFFFFFFFF for x in self.cmd('mem %s 0x%x 32 %d' % (core, addr, n)).split()]
        return list(struct.unpack('<%df' % n, struct.pack('<%dI' % n, *w)))
    def boot(self):
        """Reset del sistema y arranque desde flash (boot de emulacion)."""
        for c in ('cpu1',):
            self.cmd('halt cpu1'); self.cmd('reset cpu1')
            self.ev('cpu1', '*(unsigned long *)0xD00 = 0x5AFFFFFF')
            self.ev('cpu1', '*(unsigned long *)0xD04 = 0x00000003')
            self.cmd('run cpu1')
        for c in self.cores:
            if c != 'cpu1':
                try: self.cmd('run ' + c)
                except RuntimeError: pass
    def quiet(self):
        """CPU1 parada en reset: CPU2 y CM quedan en reset y el DSP no transmite nada.
        El HIL101 se reinicia si se le carga un modelo mientras recibe trafico."""
        self.cmd('halt cpu1'); self.cmd('reset cpu1')
    def close(self):
        try: self.f.write('quit\n'); self.f.flush()
        except OSError: pass
        try: self.p.wait(20)
        except subprocess.TimeoutExpired: self.p.kill()
