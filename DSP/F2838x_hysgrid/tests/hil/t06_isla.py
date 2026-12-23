"""T06. Controladores en isla con carga resistiva de 15 ohm por fase.

Uso:       thpy t06_isla.py <conv 1|2> [modo ...]     (por defecto 1 10 12 13 15 16)
Necesita:  HIL101 en configuración 3; modelo planta_isla_<conv>.
Condiciones: modo 1       eta de 0.5 a 0.8, bus a 730 V
             modo 10      vq* de -60 a -100 V, con el bus a 200 V
             modos 12-16  bstart_en = 1 (rampa de arranque) y, en 15 y 16, pfr_en = 1
Salida:    t06_isla_c<conv>.json; t06_c<conv>_m<modo>_{arr,esc,onda}.npz
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
from t05_ctrl import NAMES
def freq(t, v):
    """Frecuencia de v con resolución de 2 mHz."""
    # maximo de la correlacion con una exponencial, alrededor de 50 Hz (ventana de Hann)
    w = np.hanning(len(v))
    g = np.arange(44, 56, 0.002)
    t = t - t[0]
    q = slice(None, None, 20)
    v = np.convolve(v, np.ones(20) / 20, 'same')
    a = [abs(np.sum((v * w)[q] * np.exp(-2j * np.pi * k * t[q]))) for k in g]
    k = int(np.argmax(a))
    return float(g[k])
def thdf(t, x, f):
    """THD cuando la frecuencia no es 50 Hz: remuestrea a un número entero de ciclos."""
    n = int((t[-1] - t[0]) * f)
    tt = np.linspace(t[0], t[0] + n / f, 200000 // 200 * n, endpoint=False)
    return thd(tt - tt[0], np.interp(tt, t, x), f)
c = int(sys.argv[1])
todo = [int(x) for x in sys.argv[2:]] or [1, 10, 12, 13, 15, 16]
K = str(c)
ac = AC1 if c == 1 else AC2
R = {}
d = Dsp(cores=('cpu1',))
try:
    d.quiet()
    load('planta_isla_%d' % c)
    plant_ao(lambda n: n)
    orders(Vdc_fuente=730, Vdc_on=1)
    ck(hil.start_simulation(), 'start')
    time.sleep(0.5)
    d.boot()
    time.sleep(2)
    L = Log(d, c)
    G = 'g_cfg.conv[%d].' % (c - 1)
    for m in todo:
        orders(Vdc_fuente=200 if m == 10 else 730)
        time.sleep(0.5)
        r = R[m] = {'nombre': NAMES[m]}
        reset_all()
        set_modes(m if c == 1 else 0, m if c == 2 else 0)
        # arranque en isla con la rampa del firmware (después de set_modes, que recarga ganancias)
        d.ev('cpu1', G + 'bstart_en = %d' % (m >= 12))
        d.ev('cpu1', G + 'pfr_en = %d' % (m in (15, 16)))
        d.ev('cpu1', 'g_cfg.seq++')
        time.sleep(0.2)
        if m == 1:
            orders(eta=0.5)
        if m == 10:
            orders(vq_ref=-60)
        r['antes'] = (state()[c - 1], fault(c), d.rd('cpu1',
                ('g_ctx1' if c == 1 else 'g_ipc_c2_c1') + '.mon.omega'))
        L.arm(10 if m < 12 else 60, c)
        orders(flags=FSM | ac | PREF)
        r['marcha'] = wait_state(c, RUN)
        if not r['marcha']:
            print(NAMES[m], 'no arranca', r['antes'], state(), fault(c))
            orders(flags=0)
            d.ev('cpu1', 'g_log.arm = 0')
            continue
        g = L.get(8)
        savez('t06_c%d_m%02d_arr' % (c, m), g.pop('t'), g)
        if m in (1, 10):
            L.arm(4)
            orders(**({'eta': 0.8} if m == 1 else {'vq_ref': -100}))
            g = L.get(8)
            savez('t06_c%d_m%02d_esc' % (c, m), g.pop('t'), g)
        else:
            time.sleep(3)
        s = ['V%d%s' % (c, k) for k in 'abc'] + ['I%d%s' % (c, k) for k in 'abcn'] + ['Vdc']
        t, x = capture(s, t=0.2, dec=4)
        f = freq(t, x['V%sa' % K])
        r.update(f=f, V=[thdf(t, x['V%d%s' % (c, k)], f) for k in 'abc'],
                I=[thdf(t, x['I%d%s' % (c, k)], f) for k in 'abc'], P=float(sum(np.mean(x['I%d%s' % (c,
                k)] * x['V%d%s' % (c, k)]) for k in 'abc')), Vdc=float(x['Vdc'].mean()),
                estado=(state()[c - 1], fault(c)))
        b = 'g_ctx1.mon.' if c == 1 else 'g_ipc_c2_c1.mon.'
        r['dsp'] = {e: float(np.mean([d.rd('cpu1', b + e) for _ in range(20)])) for e in ('vd', 'vq', 'omega',
                'p', 'q')}
        savez('t06_c%d_m%02d_onda' % (c, m), t, x)
        orders(flags=0, eta=0, vq_ref=0)
        time.sleep(0.4)
        print(NAMES[m], r['antes'], r['estado'], 'f %.3f Hz  V %.1f V THD %.2f%%  I %.2f A  P %.0f W Vdc %.1f' % (f, r['V'][0][0], max(z[1] for z in r['V']), r['I'][0][0], r['P'], r['Vdc']), {k: round(z, 2) for k, z in r['dsp'].items()}, flush=True)
finally:
    d.quiet()
    d.close()
    off()
    save('t06_isla_c%d' % c, R)
