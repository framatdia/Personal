"""T12. Arranque suave en isla hecho por el firmware (bstart_en).

Uso:       thpy t12_arranque_isla.py <conv 1|2> <modos | extra | red>
Necesita:  HIL101 en configuración 3; planta_isla_<conv> (en 'red', planta_red_<conv>).
Partes (cada una dura en torno a un minuto):
  modos   rechazo sin permiso (fallo 2), sin P-f (13) y en los modos 4 y 14; rampa de
          tensión en los modos 15, 16, 13 y 12.
  extra   cinco rearranques seguidos; subtensión al acabar la rampa con el mínimo a 245 V;
          y qué pasa sin rampa (arranque directo).
  red     con red presente el permiso no cambia nada.
Salida:    t12_c<conv>_<parte>.json; t12_c<conv>_*.npz
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
from t05_ctrl import NAMES
c = int(sys.argv[1])
K = str(c)
ac = AC1 if c == 1 else AC2
R = {}
G = 'g_cfg.conv[%d].' % (c - 1)
FORM = (15, 16, 13, 12)
PI = (4, 15, 16)
parte = sys.argv[2]
SIG = ['V%d%s' % (c, k) for k in 'abc'] + ['I%d%s' % (c, k) for k in 'abc'] + ['Vdc']
d = Dsp(cores=('cpu1',))
def cfg(**kw):
    for k, v in kw.items():
        d.ev('cpu1', G + k.replace('__', '.') + ' = %s' % v)
    d.ev('cpu1', 'g_cfg.seq++')
    time.sleep(0.15)
def prep(m, **kw):
    """Rearma, pide el modo y aplica la configuración. P-f activado en los modos PI-VSG."""
    reset_all()
    set_modes(m if c == 1 else 0, m if c == 2 else 0)
    cfg(**{'pfr_en': int(m in PI), 'pvc_en': 1, **kw})
def intenta():
    """Da marcha y dice si ha arrancado"""
    orders(flags=FSM | ac)
    r = wait_state(c, RUN, 1.0)
    time.sleep(0.3)
    return r
def marcha(t=2.0):
    """Da marcha con la captura armada: tensión final y máxima, pico de corriente y duración de la subida"""
    tt, x = capture(SIG, t=t, dec=32, post=lambda: (time.sleep(0.1), orders(flags=FSM | ac)))
    n = max(1, int(0.02 / (tt[1] - tt[0])))
    w = np.ones(n) / n
    v = np.sqrt(np.convolve(sum(x['V%d%s' % (c, k)] ** 2 for k in 'abc') / 3, w, 'same'))
    i = max(float(np.abs(x['I%d%s' % (c, k)]).max()) for k in 'abc')
    f = float(v[-3 * n:-n].mean())
    a = np.argmax(v > 0.05 * f)
    b = np.argmax(v > 0.95 * f)
    return tt, x, {'Vfin': f, 'Vmax': float(v[n:-n].max()), 'Ipk': i, 't_5_95': float(tt[b] - tt[a]),
            'estado': (state()[c - 1], fault(c))}
try:
    d.quiet()
    load('planta_%s_%d' % ('red' if parte == 'red' else 'isla', c))
    plant_ao(lambda n: n)
    orders(Vdc_fuente=730, Vdc_on=1)
    ck(hil.start_simulation(), 'start')
    time.sleep(0.5)
    d.boot()
    time.sleep(2)
    if parte == 'modos':
        prep(15, bstart_en=0)
        R['sin_permiso'] = (intenta(), state()[c - 1], fault(c))
        print('sin permiso', R['sin_permiso'], flush=True)
        prep(15, bstart_en=1, pfr_en=0)
        R['sin_pfr'] = (intenta(), state()[c - 1], fault(c))
        print('sin P-f', R['sin_pfr'], flush=True)
        for m in (4, 14):
            prep(m, bstart_en=1)
            R['rechazo%d' % m] = (intenta(), state()[c - 1], fault(c))
            print('modo', m, R['rechazo%d' % m], flush=True)
        for m in FORM:
            prep(m, bstart_en=1)
            t, x, r = marcha()
            savez('t12_c%d_m%02d' % (c, m), t, x)
            time.sleep(3)
            t, y = capture(SIG, t=0.2, dec=4)
            r.update(V=[thd(t, y['V%d%s' % (c, k)]) for k in 'abc'],
                    P=float(sum(np.mean(y['I%d%s' % (c, k)] * y['V%d%s' % (c, k)]) for k in 'abc')),
                    final=(state()[c - 1], fault(c)), f=rd('can_f' + K))
            R[m] = r
            print(NAMES[m], {k: (round(v, 2) if isinstance(v, float) else v) for k, v in r.items() if k != 'V'},
                    flush=True)
            orders(flags=FSM)
            time.sleep(0.5)
    if parte == 'extra':
        prep(15, bstart_en=1)
        L = R['rearranques'] = []
        for _ in range(5):
            L.append(marcha(1.6)[2])
            orders(flags=FSM)
            time.sleep(0.6)
        print('rearranques', [(round(q['Vfin'], 1), round(q['Ipk'], 1), q['estado']) for q in L], flush=True)
        prep(15, bstart_en=1, g__lim_vrms_min=245)
        t, x, r = marcha()
        savez('t12_c%d_subt' % c, t, x)
        R['subtension'] = r
        print('minimo a 245 V', r, flush=True)
        for m in FORM:
            prep(m, bstart_en=0, g__lim_vrms_min=0)
            t, x, r = marcha(0.6)
            savez('t12_c%d_directo_m%02d' % (c, m), t, x)
            R['directo%d' % m] = r
            print('arranque directo', NAMES[m], r, flush=True)
    if parte == 'red':
    # Con red presente el permiso no debe cambiar nada: sin rampa y sin corriente apreciable
        for m in FORM:
            prep(m, bstart_en=1, pfr_en=0)
            t, x, r = marcha(1.0)
            savez('t12_c%d_red_m%02d' % (c, m), t, x)
            R['red%d' % m] = r
            print('con red', NAMES[m], r, flush=True)
            orders(flags=FSM)
            time.sleep(0.5)
finally:
    try:
        orders(flags=0)
    except Exception:
        pass
    d.quiet()
    d.close()
    off()
    save('t12_c%d_%s' % (c, parte), R)
