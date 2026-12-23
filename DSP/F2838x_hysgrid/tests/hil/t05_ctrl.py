"""T05. Controladores contra red: arranque, régimen permanente y escalones de consigna.

Uso:       thpy t05_ctrl.py <conv 1|2> [modo ...]     (p. ej. t05_ctrl.py 1 3 15)
Necesita:  HIL101 en configuración 3; modelo planta_red_<conv>; bus a 730 V.
Escalones: modo 2      iq a -15 A y después id a 10 A
           modos 3, 8  P a 0.4 pu y después Q a 0.2 pu
           modo 11     se quita la fuente de continua; Vdc* de 730 a 755 V; id a 10 A
           los demás   P a 0.3 pu y después Q a 0.1 pu
Salida:    t05_c<conv>_<modos>.json; t05_c<conv>_m<modo>_<variable>.npz (transitorio, del
           registrador del DSP) y _onda.npz (corrientes y tensiones, del HIL)
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
NAMES = {1: 'OPEN_LOOP', 2: 'CC_DQ', 3: 'CC_PQ', 4: 'PI_VSG_CC', 8: 'CC_AB', 10: 'VC_DQ', 11: 'STATCOM',
        12: 'S_OL', 13: 'S_VC', 14: 'S_CC', 15: 'PI_VSG_VC', 16: 'PI_VSG_OL'}
SB = 20000.0
def metr(t, y, t0, y0, y1):
    """error final, sobreoscilacion (%) y tiempo al 5 % del escalon."""
    f = float(np.mean(y[-len(y) // 10:]))
    s = y1 - y0
    z = (y - y0) / s
    k = t > t0
    out = np.where(np.abs(z - (f - y0) / s) > 0.05)[0]
    return {'ref': y1, 'final': f, 'sobreosc_%': float(100 * (z[k].max() - (f - y0) / s)),
            't5_ms': float(1e3 * (t[out[-1]] - t0)) if len(out) else 0.0}
def steady(c, n=0.2):
    """Régimen permanente en n segundos: P, Q, eficaces, THD y bus, calculados con las señales del HIL."""
    s = ['I%d%s' % (c, k) for k in 'abcn'] + ['V%d%s' % (c, k) for k in 'abc'] + ['Vdc', 'Ifuente']
    t, x = capture(s, t=n, dec=4)
    P = float(sum(np.mean(x['I%d%s' % (c, k)] * x['V%d%s' % (c, k)]) for k in 'abc'))
    a, b, g = 'abc'
    Q = float(np.mean(sum((x['V%d%s' % (c, q)] - x['V%d%s' % (c, r)]) * x['I%d%s' % (c, p)] for p, q,
            r in (('a', 'b', 'c'), ('b', 'c', 'a'), ('c', 'a', 'b')))) / np.sqrt(3))
    r = {'P': P, 'Q': Q, 'I': [thd(t, x['I%d%s' % (c, k)]) for k in 'abc'],
            'V': [thd(t, x['V%d%s' % (c, k)]) for k in 'abc'], 'In_rms': float(x['I%dn' % c].std()),
            'Vdc': (float(x['Vdc'].min()), float(x['Vdc'].max())), 'Idc': float(x['Ifuente'].mean())}
    return t, x, r
if __name__ == '__main__':
    c = int(sys.argv[1])
    todo = [int(x) for x in sys.argv[2:]] or [2, 3, 8, 4, 15, 16, 12, 13, 14]
    ac = AC1 if c == 1 else AC2
    R = {}
    K = str(c)
    d = Dsp(cores=('cpu1',))
    try:
        d.quiet()
        load('planta_red_%d' % c)
        plant_ao(lambda n: n)
        orders(Vdc_fuente=730, Vdc_on=1)
        ck(hil.start_simulation(), 'start')
        time.sleep(0.5)
        d.boot()
        time.sleep(2)
        L = Log(d, c)
        for m in todo:
            r = R[m] = {'nombre': NAMES[m]}
            reset_all()
            set_modes(m if c == 1 else 0, m if c == 2 else 0)
            # va en otra trama CAN que la orden de marcha
            if m == 11:
                orders(vdc_ref=730)
                time.sleep(0.3)
            orders(flags=FSM | ac | PREF)
            r['marcha'] = wait_state(c, RUN)
            time.sleep(0.6 if m in (2, 3, 8, 11) else 2.0)
            r['estado0'] = (state()[c - 1], fault(c))
            # En marcha y sin consigna
            t, x, r['reposo'] = steady(c)
            if m == 2:
                esc = [('iq' + K, 'iq', -15.0, 4, 1.0), ('id' + K, 'id', 10.0, 4, 1.0)]
            elif m in (3, 8):
                esc = [('p' + K, 'p', 0.4, 12, SB), ('q' + K, 'q', 0.2, 12, SB)]
            elif m == 11:
                orders(Vdc_on=0)
                time.sleep(1)
                esc = [('vdc_ref', 'vdc', 755.0, 20, 1.0), ('id' + K, 'id', 10.0, 2, 1.0)]
            else:
                esc = [('p' + K, 'p', 0.3, 60, SB), ('q' + K, 'q', 0.1, 60, SB)]
            # (consigna, variable registrada, valor final, diezmado del registrador, base)
            for ordn, var, ref, dec, sc in esc:
                L.arm(dec)
                time.sleep(0.02 if dec < 20 else 0.1)
                orders(**{ordn: ref})
                g = L.get(12)
                y = g[var]
                # Instante del escalón: cuando la variable se separa un 5 % del valor inicial
                y0 = float(np.mean(y[:20]))
                lim = 0.05 * (ref * sc - y0)
                i0 = int(np.argmax(np.abs(y - y0) > abs(lim)))
                r[var] = metr(g['t'], y, g['t'][max(i0 - 1, 0)], y0, ref * sc)
                savez('t05_c%d_m%02d_%s' % (c, m, var), g.pop('t'), g)
            time.sleep(0.3)
            r['estado1'] = (state()[c - 1], fault(c))
            t, x, r['carga'] = steady(c)
            savez('t05_c%d_m%02d_onda' % (c, m), t, x)
            if m == 11:
                orders(Vdc_on=1)
            orders(flags=FSM, p1=0, q1=0, p2=0, q2=0, id1=0, iq1=0, id2=0, iq2=0)
            time.sleep(0.4)
            r['parado'] = state()[c - 1]
            q = r['carga']
            print(NAMES[m], r['marcha'], r['estado0'], r['estado1'], '\n   ',
                    {k: {a: round(b, 2) for a, b in v.items()} for k,
                    v in r.items() if k in ('id', 'iq', 'p', 'q', 'vdc')},
                  '\n    HIL: P %.0f Q %.0f THDi %.2f%% I %.2f A V %.1f THDv %.2f%% Vdc %.1f-%.1f' % (q['P'],
                          q['Q'], max(z[1] for z in q['I']), q['I'][0][0], q['V'][0][0],
                          max(z[1] for z in q['V']), *q['Vdc']), 'reposo P %.0f Q %.0f I %.2f' % (r['reposo']['P'], r['reposo']['Q'], r['reposo']['I'][0][0]), flush=True)
        R['isr'] = {e: d.rd('cpu1', e) for e in ('g_isr_cycles_max', 'g_adc_ovf', 'g_dma_late',
                'g_ipc_c2_c1.isr_cycles')}
        print(R['isr'])
    finally:
        try:
            orders(flags=0)
        except Exception:
            pass
        d.quiet()
        d.close()
        off()
        save('t05_c%d_%s' % (c, '_'.join(map(str, todo))), R)
