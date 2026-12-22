"""Arnes de ensayo: HIL101 + HIL DSP 180 + controlCARD F28388D."""
import os, sys, time, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import thcc; thcc.use()
import typhoon.api.hil as hil
import numpy as np
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
RES = os.path.join(ROOT, 'tests', 'results')
FSM, AC1, AC2, SYNC, PREF, PRIM, RESET = 1, 2, 4, 8, 16, 32, 64
# AO del HIL -> ADC (HIL DSP 180): sensores de la placa (25 A/V y 234 V/V con 1.5 V de centro)
KI, KV, KVDC, KIDC, OFS = 25.0, 234.0, 288.5893, 50.0, 1.5
# AO2 no llega al ADC (puente R26 en posicion AI2): el neutro del conv.1 va por AO16
AO = {7: 'I1a', 8: 'I1b', 1: 'I1c', 9: 'V1a', 10: 'V1b', 11: 'V1c',
      3: 'I2a', 4: 'I2b', 5: 'I2c', 6: 'I2n', 12: 'V2a', 13: 'V2b', 14: 'V2c', 15: 'Vdc', 16: 'I1n'}
def ao_scale(n): return (KVDC, 0.0) if n == 'Vdc' else (KI, OFS) if n[0] == 'I' else (KV, OFS)
DO_HIGH = (1, 2, 3, 4, 5, 6, 7, 8, 13, 14, 15, 16)       # DIN (seta) y fallos de driver: activos a nivel bajo

def ck(ok, what):
    if not ok: raise RuntimeError('HIL: fallo en ' + what)

def load(model):
    hil.set_text_mode(hil.RM_SYSTEM)
    try:
        if hil.is_simulation_running(): hil.stop_simulation()
    except Exception: pass
    f = os.path.join(ROOT, 'tests', 'models', model + ' Target files', model + '.cpd')
    for k in range(9):              # si el HIL se ha reiniciado tarda unos 40 s en volver
        if hil.load_model(f): break
        print('  HIL no disponible, reintento %d' % (k + 1), flush=True); time.sleep(10)
    else: raise RuntimeError('HIL: no se puede cargar ' + model)
    for ch in range(1, 17):                               # el ADC del DSP admite 0-3 V
        ck(hil.enable_ao_limiting(ch, 0.0, 3.0), 'limite AO %d' % ch)
    for ch in range(1, 33):
        ck(hil.set_digital_output(ch, swControl=True, value=1 if ch in DO_HIGH else 0), 'DO %d' % ch)

def plant_ao(names):
    for ch, n in AO.items():
        k, o = ao_scale(n)
        ck(hil.set_analog_output(ch, names(n), scaling=k, offset=o), 'AO %d %s' % (ch, n))

def orders(**kw):
    for k, v in kw.items(): ck(hil.set_scada_input_value(k, v), 'consigna ' + k)

def rd(*names):
    v = hil.read_analog_signals(list(names))
    return v[0] if len(names) == 1 else dict(zip(names, v))

def capture(names, dig=(), t=0.04, dec=1, trig=None, post=None):
    """Captura; devuelve (t, dict nombre->vector). post() se llama con la captura ya armada."""
    step = hil.get_sim_step()
    n = int(t / (step * dec)) // 2 * 2
    buf = []
    ck(hil.start_capture([dec, len(names), n, bool(dig)], trig or ['Forced'], [list(names), list(dig)], dataBuffer=buf, timeout=30), 'captura')
    if post: post()
    while hil.capture_in_progress(): time.sleep(0.01)
    if not buf: raise RuntimeError('captura vacia')
    s, y, x = buf[0]
    return np.asarray(x), {a: np.asarray(b) for a, b in zip(s, y)}

def save(name, d):
    json.dump(d, open(os.path.join(RES, name + '.json'), 'w'), indent=1, default=lambda o: o.tolist() if hasattr(o, 'tolist') else float(o))
def savez(name, t, d): np.savez_compressed(os.path.join(RES, name + '.npz'), t=t, **d)
def off():
    try: hil.stop_simulation()
    except Exception: pass

# ---- Maniobras con el DSP (ordenes por CAN desde el HIL) ----
OFFS, READY, RUN, FAULT = 0, 1, 2, 3
def state():
    e = int(rd('can_estados')); return e & 15, e >> 4
def wait_state(c, st, t=3.0):
    t0 = time.time()
    while time.time() - t0 < t:
        if state()[c - 1] == st: return True
        time.sleep(0.03)
    return False
def fault(c): return int(rd('can_fallo%d' % c)), int(rd('can_nolisto%d' % c))
def reset_all():
    """Para, rearma y deja los dos convertidores habilitados (READY)."""
    orders(can_en=1, flags=0, p1=0, q1=0, p2=0, q2=0, id1=0, iq1=0, id2=0, iq2=0, eta=0, vd_ref=0, vq_ref=0, vdc_ref=0); time.sleep(0.25)
    orders(flags=RESET); time.sleep(0.25); orders(flags=0); time.sleep(0.15); orders(flags=FSM); time.sleep(0.25)
    return state()
def set_modes(m1=0, m2=0): orders(modo1=m1, modo2=m2); time.sleep(0.25)

# ---- Registrador interno del DSP (100 ms a 10 kHz con dec = 2) ----
LOGV = ['id', 'iq', 'vd', 'vq', 'p', 'q', 'omega']
class Log:
    def __init__(self, d, conv):
        self.d, self.conv = d, conv
        d.ev('cpu1', 'g_log.arm = 0'); base = 'g_ctx1.mon' if conv == 1 else 'g_ipc_c2_c1.mon'
        for k, v in enumerate(LOGV): d.ev('cpu1', 'g_log.src[%d] = &%s.%s' % (k, base, v))
        d.ev('cpu1', 'g_log.src[7] = &g_meas1.vdc')
    def arm(self, dec=2, trig=0):
        self.dec = dec; d = self.d
        for e in ('g_log.active = 0', 'g_log.done = 0', 'g_log.dec = %d' % dec, 'g_log.trig = %d' % trig, 'g_log.arm = 1'): d.ev('cpu1', e)
    def get(self, tmax=10.0):
        t0 = time.time()
        while not self.d.rd('cpu1', 'g_log.done'):
            if time.time() - t0 > tmax: raise RuntimeError('registrador sin terminar')
            time.sleep(0.02)
        x = np.array(self.d.floats('cpu1', 0xE000, 8000)).reshape(-1, 8)
        r = {v: x[:, k] for k, v in enumerate(LOGV)}; r['vdc'] = x[:, 7]; r['t'] = np.arange(1000) * self.dec * 50e-6
        return r

def thd(t, x, f=50.0, nh=50):
    """Fundamental (rms) y THD (%) en un numero entero de ciclos."""
    dt = t[1] - t[0]; n = int(round(int((t[-1] - t[0] + dt) * f + 1e-6) / f / dt)); X = np.fft.rfft(x[:n]) / n * 2
    k = int(round(n * dt * f)); h = np.abs(X[k::k][:nh]) / np.sqrt(2)
    return float(h[0]), float(100 * np.sqrt(np.sum(h[1:] ** 2)) / h[0]) if h[0] > 1e-6 else float('nan')
