"""T09. Los dos convertidores a la vez, en back-to-back y sin fuente de continua.

Uno regula el bus (STATCOM) y el otro impone la potencia; después se intercambian.

Uso:       thpy t09_b2b.py
Necesita:  HIL101 en configuración 3; modelo planta_red_1.
Casos:     A STATCOM + CC_PQ     B STATCOM + PI_VSG_VC
           C CC_PQ + STATCOM     D PI_VSG_VC + STATCOM     (convertidor 1 + convertidor 2)
Entre A y B, 60 s invirtiendo la potencia cada 3 s con CAN y Ethernet a la vez.
Salida:    t09_b2b.json; t09_<caso>_<paso>.npz
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
from t05_ctrl import NAMES, SB
R = {}
d = Dsp(cores=('cpu1',))
SIG = ['Vdc'] + ['%s%d%s' % (a, c, k) for c in (1, 2) for a in 'IV' for k in 'abc']
def pq(x, c):
    """P y Q instantáneas del convertidor c a partir de las señales del HIL"""
    v, i = [[x['%s%d%s' % (a, c, k)] for k in 'abc'] for a in 'VI']
    return sum(a * b for a, b in zip(v, i)), ((v[1] - v[2]) * i[0] + (v[2] - v[0]) * i[1] + (v[0] - v[1]) * i[2]) / np.sqrt(3)
def cnt():
    """Contadores del DSP que delatan ciclos o tramas perdidos"""
    return {e: d.rd('cpu1', e) for e in ('g_isr_count', 'g_adc_ovf', 'g_dma_late', 'g_dma_wait_max',
            'g_isr_cycles_max', 'g_ipc_c2_c1.isr_cycles', 'g_ipc_cm_c1.rx_errors',
            'g_ipc_cm_c1.can_busoff_count', 'g_tz1_count')}
def run(tag, m1, m2, steps):
    """Un caso. dc = convertidor que regula el bus, ac = el otro. En steps, '#' es el número de ac."""
    dc, ac = (1, 2) if m1 == 11 else (2, 1)
    F = {1: AC1, 2: AC2}
    k = str(ac)
    r = R[tag] = {'modos': (NAMES[m1], NAMES[m2]), 'pasos': []}
    orders(Vdc_on=1)
    reset_all()
    set_modes(m1, m2)
    orders(vdc_ref=730)
    time.sleep(0.3)
    orders(flags=FSM | F[dc])
    a = wait_state(dc, RUN)
    time.sleep(0.8)
    # El bus ya está regulado: se quita la fuente y sólo queda el condensador
    orders(Vdc_on=0)
    time.sleep(0.8)
    orders(flags=FSM | AC1 | AC2 | PREF)
    b = wait_state(ac, RUN)
    time.sleep(1.5)
    r['marcha'] = (a, b)
    print('==', tag, r['modos'], 'marcha', a, b, 'estado', state(), fault(1), fault(2), 'Vdc %.1f' % rd('Vdc'),
            flush=True)
    for o, val, txt in steps:
        t, x = capture(SIG, t=1.6, dec=32, post=lambda: (time.sleep(0.25), orders(**{o.replace('#', k): val})))
        savez('t09_%s_%s' % (tag, txt), t, x)
        n = -int(0.2 / (t[1] - t[0]))
        p = {}
        for c in (1, 2):
            P, Q = pq(x, c)
            p[c] = (float(P[n:].mean()), float(Q[n:].mean()))
        t2, y = capture(SIG, t=0.2, dec=4)
        w = {c: (thd(t2, y['I%da' % c]), thd(t2, y['V%da' % c])) for c in (1, 2)}
        q = {'orden': (o.replace('#', k), val), 'P1Q1': p[1], 'P2Q2': p[2],
                'Vdc': (float(x['Vdc'].min()), float(x['Vdc'].max()), float(x['Vdc'][n:].mean())),
                'I1': w[1][0], 'I2': w[2][0], 'estado': (state(), fault(1), fault(2))}
        r['pasos'].append(q)
        print('  %-10s' % txt, q['orden'], 'P1 %.0f Q1 %.0f  P2 %.0f Q2 %.0f' % (*p[1], *p[2]),
                'Vdc %.1f..%.1f fin %.1f' % q['Vdc'], 'I1 %.2f A THD %.1f%%  I2 %.2f A THD %.1f%%' % (*w[1][0],
                *w[2][0]), q['estado'], flush=True)
    return dc, ac
try:
    d.quiet()
    load('planta_red_1')
    plant_ao(lambda n: n)
    orders(Vdc_fuente=730, Vdc_on=1)
    ck(hil.start_simulation(), 'start')
    time.sleep(0.5)
    d.boot()
    time.sleep(2)
    S = [('p#', 0.4, 'P+0.4'), ('p#', -0.4, 'P-0.4'), ('q#', 0.2, 'Q+0.2')]
    run('A', 11, 3, S + [('id1', 8.0, 'id1+8')])
    d.ev('cpu1', 'g_isr_cycles_max = 0')
    orders(eth_en=1)
    c0 = cnt()
    h0 = rd('rx_ST_cnt', 'eth_count')
    t0 = time.time()
    s = []
    while time.time() - t0 < 60:
        orders(p2=0.4 if int((time.time() - t0) / 3) % 2 else -0.4)
        time.sleep(1)
        s.append((*state(), rd('Vdc')))
    c1 = cnt()
    h1 = rd('rx_ST_cnt', 'eth_count')
    R['resistencia'] = {'t': time.time() - t0, 'ini': c0, 'fin': c1, 'tramas': {k: h1[k] - h0[k] for k in h0},
            'siempre_RUN': all(a == b == RUN for a, b, _ in s), 'Vdc': (min(z[2] for z in s),
            max(z[2] for z in s)), 'fallos': (fault(1), fault(2))}
    print('60 s', R['resistencia'], flush=True)
    orders(eth_en=0)
    run('B', 11, 15, S)
    run('C', 3, 11, S + [('id2', 8.0, 'id2+8')])
    run('D', 15, 11, S)
finally:
    try:
        orders(flags=0)
    except Exception:
        pass
    d.quiet()
    d.close()
    off()
    save('t09_b2b', R)
