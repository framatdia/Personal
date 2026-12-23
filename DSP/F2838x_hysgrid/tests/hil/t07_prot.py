"""T07. Protecciones: por hardware, por software, drivers, seta, rearme, comunicaciones y CPU2.

Uso:       thpy t07_prot.py
Necesita:  HIL101 en configuración 1; modelo io_a (sin planta). Los dos convertidores en
           lazo abierto con eta = 0; la "corriente" es la fuente sa sacada por la AO.
Partes:
  1. Sobrecorriente en los 8 canales y sobretensión de bus. Tiempo desde que la señal
     cruza el umbral hasta que la última puerta queda a 0. En 'hw' se suben los límites
     de software para que sólo pueda actuar el hardware (fallo 9); en 'sw', al revés.
  2. Fallo de cada driver y seta: dispara sólo el convertidor afectado (la seta, los dos).
  3. Rearme: hace falta la orden de reset con la marcha quitada.
  4. Pérdida de consignas: fallo 10 a los 500 ms.
  5. CPU2 en reset: CPU1 lo detecta (fallo 11) y quita los enables del convertidor 2.
Salida:    t07_prot.json; t07_{hw,sw}_<canal>.npz (primer disparo de cada canal)
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
R = {}
T0 = time.time()
def log(*a):
    print('[%5.1f]' % (time.time() - T0), *a, flush=True)
# Entradas digitales del HIL con las seis puertas de fase de cada convertidor
DIP = {1: (1, 7, 2, 8, 3, 9), 2: (5, 11, 6, 12, 14, 16)}
# Salida analógica de cada medida
CHN = {'I1a': 7, 'I1b': 8, 'I1c': 1, 'I1n': 16, 'I2a': 3, 'I2b': 4, 'I2c': 5, 'I2n': 6, 'Vdc': 15}
d = Dsp(cores=('cpu1',))
def base():
    # Tensiones a 0 (OPEN_LOOP no exige minimo) para poder usar la fuente 'sa' como corriente
    plant_ao(lambda n: 'cte' if n == 'Vdc' else 'const_0V')
    hil.set_source_sine_waveform('F_sa', rms=0, frequency=1000)
    hil.set_source_constant_value('F_cte', 750)
def marcha():
    """Rearma y pone en marcha los dos convertidores en lazo abierto con eta = 0."""
    s = reset_all()
    orders(flags=FSM | AC1 | AC2, eta=0.0)
    return wait_state(1, RUN), wait_state(2, RUN)
# Límites de software y número de hilos (con 4 se vigila también el neutro)
def lims(ipk=34.0, vdc=770.0, wires=3):
    for k in (0, 1):
        d.ev('cpu1', 'g_cfg.conv[%d].g.lim_ipk_max = %g' % (k, ipk))
        d.ev('cpu1', 'g_cfg.conv[%d].g.lim_vdc_max = %g' % (k, vdc))
        d.ev('cpu1', 'g_cfg.conv[%d].wires = %d' % (k, wires))
    d.ev('cpu1', 'g_cfg.seq++')
    time.sleep(0.2)
def event(name, conv, set_fault, sig, conv2phys, thr, below=False):
    """Provoca un sobrevalor en el canal y mide cruce del umbral -> PWM a cero."""
    global PW
    t, x = capture([sig], ['HIL0 digital input %d' % p for p in DIP[conv]], t=0.06, dec=1,
            post=lambda: (time.sleep(0.012), set_fault()))
    y = conv2phys(x[sig])
    PW = [x['HIL0 digital input %d' % p] > 0.5 for p in DIP[conv]]
    g = np.array([x['HIL0 digital input %d' % p] > 0.5 for p in DIP[conv]]).any(0)
    dt = t[1] - t[0]
    on = np.where(g)[0]
    z = int(on[-1]) + 1 if len(on) else None
    return t, y, g, (None if z is None or z >= len(t) - 100 else z)
try:
    d.quiet()
    load('io_a')
    base()
    ck(hil.start_simulation(), 'start')
    d.boot()
    time.sleep(2)
    orders(can_en=1)
    time.sleep(0.2)
    set_modes(1, 1)
    print('hil', hil.get_sim_step())
    # 1. Escalon de la magnitud: senoidal de 1 kHz y 37.5 A de pico (HW) o de 50 Hz y 34.6 A (SW); bus de
    #    750 a 880 V (HW) o 780 V (SW). Umbrales: 35 A y 850 V por hardware, 34 A y 770 V por software
    for modo in ('hw', 'sw'):
        lims(*((1000.0, 2000.0, 4) if modo == 'hw' else (34.0, 770.0, 4)))
        R[modo] = {}
        for n, ao in CHN.items():
            c = 2 if n[1] == '2' else 1
            k0, o0 = ao_scale(n)
            r = R[modo][n] = {'us': [], 'fallo': [], 'estado': []}
            for rep in range(5 if modo == 'hw' else 2):
                ok = marcha()
                time.sleep(0.05)
                if n != 'Vdc':
                    hil.set_analog_output(ao, 'sa', scaling=k0, offset=o0)
                u = {'hw': 850.0, 'sw': 770.0}[modo] if n == 'Vdc' else {'hw': 35.0, 'sw': 34.0}[modo]
                if n == 'Vdc':
                    sf = lambda: hil.set_source_constant_value('F_cte', 880 if modo == 'hw' else 780)
                else:
                    sf = lambda: hil.set_source_sine_waveform('F_sa',
                            rms=(37.5 if modo == 'hw' else 34.6) / 2 ** 0.5,
                            frequency=1000 if modo == 'hw' else 50)
                t, y, g, z = event(n, c, sf, 'cte' if n == 'Vdc' else 'sa', lambda v: v, u)
                time.sleep(0.15)
                s_ = state()
                r['fallo'].append((fault(1)[0], fault(2)[0]))
                r['estado'].append(s_)
                r.setdefault('marcha', []).append(ok)
                w = np.where(np.abs(y) >= u)[0]
                if z and len(w):
                    r['us'].append(float(z - w[0]) * float(t[1] - t[0]) * 1e6)
                    a = max(0, w[0] - 300)
                    if rep == 0:
                        np.savez_compressed(os.path.join(RES, 't07_%s_%s.npz' % (modo, n)),
                                t=(np.arange(a, w[0] + 900) - w[0]) * 1.0, y=y[a:w[0] + 900],
                                pwm=np.array(PW)[:, a:w[0] + 900])
                base()
            log(modo, n, 'us', [round(x, 1) for x in r['us']], 'fallo', r['fallo'], 'estado', r['estado'][0],
                    'marcha', all(all(x) for x in r['marcha']))
    lims()
    # 2. Fault de cada driver y seta: solo debe parar el convertidor afectado (la seta, los dos)
    R['drv'] = {}
    for do in (5, 6, 7, 8, 13, 14, 15, 16, 1):
        ok = marcha()
        time.sleep(0.1)
        hil.set_digital_output(do, swControl=True, value=0)
        time.sleep(0.25)
        s = state()
        f = fault(1)[0], fault(2)[0]
        p = [int(max(max(hil.read_digital_input(q) for q in DIP[c]) for _ in range(20))) for c in (1, 2)]
        ts = d.rd('cpu1', 'g_trip_status')
        hil.set_digital_output(do, swControl=True, value=1)
        time.sleep(0.1)
        R['drv'][do] = {'marcha': ok, 'estado': s, 'fallo': f, 'pwm': p, 'ts': ts}
        log('DO%d' % do, R['drv'][do])
    # 3. Un FAULT no se rearma solo ni con marcha dada
    marcha()
    hil.set_digital_output(5, swControl=True, value=0)
    time.sleep(0.2)
    hil.set_digital_output(5, swControl=True, value=1)
    time.sleep(0.5)
    a = state()
    orders(flags=FSM | AC1 | AC2 | RESET)
    time.sleep(0.4)
    b = state()
    orders(flags=0)
    time.sleep(0.2)
    orders(flags=RESET)
    time.sleep(0.3)
    R['rearme'] = {'sin_reset': a, 'reset_con_marcha': b, 'reset_parado': state()}
    log('rearme', R['rearme'])
    # 4. Perdida de consignas en marcha
    marcha()
    time.sleep(0.2)
    t0 = time.time()
    orders(can_en=0)
    while state()[0] == RUN and time.time() - t0 < 2:
        time.sleep(0.005)
    R['timeout'] = {'t': time.time() - t0, 'estado': state(), 'fallo': (fault(1)[0], fault(2)[0])}
    orders(can_en=1)
    log('sin CAN', R['timeout'])
    # 5. CPU2 en reset con los dos en marcha
    marcha()
    time.sleep(0.2)
    d.cmd('halt cpu1') if 0 else None
    # Registro CPU2RESCTL: clave 0xA5A5 y bit de reset
    d.ev('cpu1', '*(unsigned long *)0x5D122 = 0xA5A50001')
    v = d.ev('cpu1', '*(unsigned long *)0x5D122')
    time.sleep(0.5)
    R['cpu2'] = {'reg': v, 'g_cpu2_dead': d.rd('cpu1', 'g_cpu2_dead'), 'estado': state(),
            'fallo': (fault(1)[0], fault(2)[0]), 'pwm2': int(max(max(hil.read_digital_input(q)
            for q in DIP[2]) for _ in range(30))), 'enable2': int(hil.read_digital_input(20))}
    log('CPU2 en reset', R['cpu2'])
finally:
    try:
        orders(flags=0)
    except Exception:
        pass
    d.quiet()
    d.close()
    off()
    save('t07_prot', R)
