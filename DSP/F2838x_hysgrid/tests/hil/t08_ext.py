"""T08. Lazos externos, perturbaciones de red, 4 hilos y modulación.

Uso:       thpy t08_ext.py <conv 1|2> [pfr pvc frec hueco 4h svpwm]
Necesita:  HIL101 en configuración 3; modelo planta_red_<conv>; bus a 730 V.
Partes:
  pfr    modo 3 con pfr_en = 1: P frente a la frecuencia de red.
  pvc    modo 3 con pvc_en = 1: Q frente a la tensión de red.
  frec   red a 49.5 Hz en rampa o de golpe, con 6 kW (modos 3, 4, 13 y 15).
  hueco  red a 200 y a 100 V en modo 3: el segundo tiene que disparar.
  4h     red con un 2 % de 3er armónico homopolar, modo 8: neutro con 3 y 4 hilos.
  svpwm  modo 3 con las dos modulaciones: el índice máximo baja con la secuencia cero.
Salida:    t08_c<conv>_<partes>.json; t08_*.npz
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
from t05_ctrl import steady, SB
c = int(sys.argv[1])
todo = sys.argv[2:] or ['pfr', 'pvc', 'frec', 'hueco', '4h', 'svpwm']
K = str(c)
ac = AC1 if c == 1 else AC2
R = {}
VN = 400 / 3 ** 0.5
CF = 'g_cfg.conv[%d].' % (c - 1)
MON = 'g_ctx1.mon.' if c == 1 else 'g_ipc_c2_c1.mon.'
d = Dsp(cores=('cpu1',))
# Tensión (eficaz por fase) y frecuencia de la red; ramp = duración de la rampa en segundos
def grid(rms=230, f=50.0, ramp=0.0):
    if isinstance(rms, list):
        rms = rms[0]
    ck(hil.set_source_sine_waveform('Vred%d' % c, rms=rms, frequency=f, phase=0, ramp_time=ramp), 'red')
def cfg(**kw):
    """Campos de g_cfg.conv[c-1] y g_cfg.seq++. Doble guión bajo = punto: g__pr_ki3 -> g.pr_ki3"""
    for k, v in kw.items():
        d.ev('cpu1', CF + k.replace('__', '.') + ' = %s' % v)
    d.ev('cpu1', 'g_cfg.seq++')
    time.sleep(0.05)
def go(m, **o):
    """Rearma, pide el modo m y da marcha. Pedir otro modo recarga ganancias y límites."""
    reset_all()
    set_modes(m if c == 1 else 0, m if c == 2 else 0)
    orders(flags=FSM | ac | PREF, **o)
    if not wait_state(c, RUN):
        raise RuntimeError('no arranca %s' % (fault(c),))
    time.sleep(1.2)
def mon(*n):
    """Media de 15 lecturas de variables de mon (P, Q, omega...) en el DSP"""
    return {e: float(np.mean([d.rd('cpu1', MON + e) for _ in range(15)])) for e in n}
try:
    d.quiet()
    load('planta_red_%d' % c)
    plant_ao(lambda n: n)
    None
    orders(Vdc_fuente=730, Vdc_on=1)
    ck(hil.start_simulation(), 'start')
    time.sleep(0.5)
    d.boot()
    time.sleep(2)
    L = Log(d, c)
    grid()
    if 'pfr' in todo:
        cfg(pvc_en=0, pfr_en=1)
        go(3)
        r = R['pfr'] = []
        for f in (50.0, 49.98, 49.8, 49.6, 50.3):
            grid(f=f)
            time.sleep(1.5)
            q = steady(c)[2]
            # Ley P-f: K = 20 pu/pu, sin descontar la banda muerta
            dw = (50 - f) / 50
            esp = 20 * dw * SB if abs(dw) >= 0.0006 else 0.0
            r.append((f, q['P'], esp, mon('omega')['omega'] / 2 / np.pi))
            print('PFR f %.2f: P %.0f W (esperado %.0f)  f medida %.3f' % r[-1], flush=True)
        grid()
        orders(flags=FSM)
        time.sleep(0.3)
        cfg(pfr_en=0)
    if 'pvc' in todo:
        cfg(pvc_en=1)
        go(3)
        r = R['pvc'] = []
        for v in (230, 222, 215, 240):
            grid(rms=[v] * 3)
            time.sleep(1.5)
            q = steady(c)[2]
            w = mon('q_pvc_pu', 'vrms[0]', 'vrms[1]', 'vrms[2]')
            vm = np.mean([w['vrms[%d]' % k] for k in range(3)])
            # Ley Q-V: K = 3.795 pu/pu, descontando la banda muerta del 2 %
            dv = (VN - vm) / VN
            esp = 3.795 * (dv - np.sign(dv) * 0.02) * SB if abs(dv) > 0.02 else 0.0
            r.append((v, q['V'][0][0], float(vm), q['Q'], float(esp)))
            print('PVC red %.0f V: PCC %.1f (DSP %.1f)  Q %.0f var (esperado %.0f)' % r[-1], flush=True)
        grid()
        orders(flags=FSM)
        time.sleep(0.3)
    if 'frec' in todo:
        for m, ramp in ((3, 0.0), (15, 0.5), (4, 0.5), (13, 0.5), (15, 0.0)):
            cfg(pvc_en=0)
            go(m, **{'p' + K: 0.3})
            time.sleep(1.5)
            cfg(pvc_en=0)
            L.arm(10 if m == 3 else 60)
            time.sleep(0.1)
            grid(f=49.5, ramp=ramp)
            g = L.get(8)
            savez('t08_c%d_frec_m%02d_%s' % (c, m, 'rampa' if ramp else 'salto'), g.pop('t'), g)
            time.sleep(1)
            q = steady(c)[2]
            r = 'frec_m%d_%s' % (m, 'rampa' if ramp else 'salto')
            R[r] = (q['P'], mon('omega')['omega'] / 2 / np.pi, state()[c - 1], fault(c))
            print(r, R[r], flush=True)
            grid()
            time.sleep(1.5)
            orders(flags=FSM, **{'p' + K: 0})
            time.sleep(0.4)
    if 'hueco' in todo:
        for v in (200, 100):
            go(3, **{'p' + K: 0.3})
            time.sleep(0.4)
            L.arm(6)
            time.sleep(0.05)
            grid(rms=[v] * 3)
            g = L.get(8)
            savez('t08_c%d_hueco%d' % (c, v), g.pop('t'), g)
            time.sleep(0.3)
            R['hueco%d' % v] = (state()[c - 1], fault(c), max(float(np.abs(g['id']).max()),
                    float(np.abs(g['iq']).max())))
            print('hueco a %d V' % v, R['hueco%d' % v], flush=True)
            grid()
            time.sleep(0.5)
            orders(flags=0, **{'p' + K: 0})
            time.sleep(0.3)
    if '4h' in todo:
        ck(hil.set_source_sine_waveform('Vred%d' % c, rms=230, frequency=50, phase=0,
                harmonics_pu=[(3, 0.02, 0)]), 'red')
        t, x, q = steady(c)
        V = [np.fft.rfft(x['V%d%s' % (c, k)][:50000]) / 25000 for k in 'abc']
        print('homopolar de red:', [(h, round(abs(sum(v[h * 10] for v in V) / 3), 2)) for h in (1, 3)], len(t))
        for w, k3 in ((3, 0), (4, 0), (4, 640)):
            cfg(wires=w, pvc_en=0, g__pr_ki3=k3)
            go(8, **{'p' + K: 0.3})
            cfg(pvc_en=0)
            time.sleep(1)
            t, x, q = steady(c)
            savez('t08_c%d_%dh_k%d' % (c, w, k3), t, x)
            R['%dh_k%d' % (w, k3)] = {'In': q['In_rms'], 'P': q['P'], 'I': q['I'],
                    'estado': (state()[c - 1], fault(c))}
            print('%d hilos, red con 3er armonico: In %.3f A rms (150 Hz %.3f)' % (w, q['In_rms'],
                    thd(t, x['I%dn' % c], 150.0)[0]), 'P %.0f' % q['P'], [round(z[0], 2) for z in q['I']],
                    R['%dh_k%d' % (w, k3)]['estado'], 'K3', k3, flush=True)
            orders(flags=FSM, **{'p' + K: 0})
            time.sleep(0.4)
        cfg(wires=3, g__pr_ki3=0)
        grid()
    if 'svpwm' in todo:
        for mod in (0, 1):
            cfg(modulation=mod, pvc_en=0)
            go(3, **{'p' + K: 0.4})
            cfg(pvc_en=0)
            time.sleep(0.8)
            q = steady(c)[2]
            L.arm(1)
            e = 'g_duty1.a'
            R['mod%d' % mod] = {'I': q['I'], 'V': q['V'], 'P': q['P']}
            if c == 1:
                d.ev('cpu1', 'g_log.src[6] = &g_duty1.a')
                L.arm(1)
                g = L.get()
                savez('t08_mod%d' % mod, g.pop('t'), g)
                R['mod%d' % mod]['eta_max'] = float(np.abs(g['omega']).max())
                L = Log(d, c)
            else:
                L.get()
            print('modulacion', mod, 'THDi %.2f%%' % max(z[1] for z in q['I']), 'P %.0f' % q['P'], 'eta max',
                    R['mod%d' % mod].get('eta_max'), flush=True)
            orders(flags=FSM, **{'p' + K: 0})
            time.sleep(0.4)
finally:
    try:
        orders(flags=0)
    except Exception:
        pass
    d.quiet()
    d.close()
    off()
    save('t08_c%d_%s' % (c, '_'.join(todo)), R)
