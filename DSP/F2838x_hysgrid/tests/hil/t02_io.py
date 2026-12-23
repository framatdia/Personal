"""T02. Periféricos: CAN, Ethernet, GPIO, ADC, PWM y sincronismo ADC-PWM.

Uso:       thpy t02_io.py [can eth gpio adc pwm]      (sin nada, todos)
Necesita:  HIL101 en configuración 1; modelos io_a, io_b e io_c.
Partes:
  can   consignas con decimales -> se comparan con g_ipc_cm_c1; cuenta de tramas en los
        dos sentidos durante 20 s; al cortar el CAN, fallo 10.
  eth   lo mismo por UDP, y prioridad del CAN sobre el Ethernet.
  gpio  cada DO a 0 -> g_din / g_drv_faults; enables y LED en DI19..24; seta.
  adc   siete niveles de tensión en cada AO, 250 muestras de cada uno -> recta.
  pwm   frecuencia, ciclo y tiempo muerto de las 8 ramas (io_a: 1-4; io_b: 5-8) y
        desfase entre núcleos y con la salida de sincronismo (io_c).
Salida:    t02_io.json (o t02_io_<partes>.json)
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
R = {}
def prep(model):
    """Carga el modelo con tensiones trifásicas y bus ficticios (fuentes sa, sb, sc y cte)."""
    load(model)
    m = {'I1a': None, 'V1a': 'sa', 'V1b': 'sb', 'V1c': 'sc', 'V2a': 'sa', 'V2b': 'sb', 'V2c': 'sc',
            'Vdc': 'cte'}
    plant_ao(lambda n: m.get(n) or 'const_0V')
    ck(hil.start_simulation(), 'start_simulation')
    time.sleep(0.5)
T0 = time.time()
def log(*a):
    print('[%5.1f]' % (time.time() - T0), *a, flush=True)
d = None
try:
    d = Dsp(cores=('cpu1',))
    d.quiet()
    prep('io_a')
    d.boot()
    time.sleep(2)
    todo = sys.argv[1:] or ['can', 'eth', 'gpio', 'adc', 'pwm']
    C = lambda *e: {x: d.rd('cpu1', x) for x in e}
    # ---------------------------------------------------------------- CAN
    if 'can' in todo:
        orders(can_en=0)
        time.sleep(0.8)
        ref = dict(flags=0, p1=0.123, q1=-0.456, id1=12.34, iq1=-23.45, p2=-0.789, q2=0.321, id2=-5.67,
                iq2=6.78, vdc_ref=712.3, eta=0.625, vd_ref=-101.5, vq_ref=-325.2)
        orders(**ref)
        a, h0, t0 = C('g_ipc_cm_c1.rx_count', 'g_ipc_cm_c1.seq'), rd('rx_ST_cnt', 'rx_M1_cnt', 'rx_M2_cnt',
                'rx_DC_cnt', 'can_latido'), time.time()
        orders(can_en=1)
        time.sleep(20)
        orders(can_en=0)
        h1 = rd('rx_ST_cnt', 'rx_M1_cnt', 'rx_M2_cnt', 'rx_DC_cnt', 'can_latido')
        dt = time.time() - t0
        time.sleep(0.05)
        b = C('g_ipc_cm_c1.rx_count', 'g_ipc_cm_c1.can_status', 'g_ipc_cm_c1.can_busoff_count')
        f = {'p1': 'p_ref_pu[0]', 'q1': 'q_ref_pu[0]', 'id1': 'id_ref[0]', 'iq1': 'iq_ref[0]',
                'p2': 'p_ref_pu[1]', 'q2': 'q_ref_pu[1]', 'id2': 'id_ref[1]', 'iq2': 'iq_ref[1]',
                'vdc_ref': 'vdc_ref', 'eta': 'eta_ol', 'vd_ref': 'vd_ref[0]', 'vq_ref': 'vq_ref[0]'}
        R['can'] = {'t': dt, 'rx_dsp': b['g_ipc_cm_c1.rx_count'] - a['g_ipc_cm_c1.rx_count'],
                'rx_hil': {k: h1[k] - h0[k] for k in h0}, 'can_status': b['g_ipc_cm_c1.can_status'],
                'busoff': b['g_ipc_cm_c1.can_busoff_count'],
                    'valores': {k: (ref[k], d.rd('cpu1', 'g_ipc_cm_c1.' + v)) for k, v in f.items()},
                            'estado': rd('can1_estado', 'can2_estado')}
        log('CAN', R['can'])
        # Perdida de comunicacion: READY -> sin tramas -> OFF con motivo 10
        reset_all()
        s0 = state()
        orders(can_en=0)
        time.sleep(0.8)
        R['can']['timeout'] = {'antes': s0, 'despues': state(), 'g_comm_timeout': d.rd('cpu1',
                'g_comm_timeout')}
        log('perdida CAN', R['can']['timeout'])
    # ---------------------------------------------------------------- Ethernet
    if 'eth' in todo:
        orders(can_en=0, eth_en=0, flags=0)
        time.sleep(0.8)
        ref = dict(p1=0.1111, q1=-0.2222, id1=3.3333, iq1=-4.4444, p2=-0.5555, q2=0.6666, id2=-7.7777,
                iq2=8.8888, vdc_ref=733.33, eta=0.4321, vd_ref=11.11, vq_ref=-222.22)
        orders(**ref)
        a, h0, t0 = C('g_ipc_cm_c1.eth_rx_count', 'g_ipc_cm_c1.rx_errors'), rd('eth_count',
                'eth_latido'), time.time()
        orders(eth_en=1)
        time.sleep(20)
        h1 = rd('eth_count', 'eth_latido')
        b = C('g_ipc_cm_c1.eth_rx_count', 'g_ipc_cm_c1.src', 'g_ipc_cm_c1.eth_link')
        dt = time.time() - t0
        R['eth'] = {'t': dt, 'rx_dsp': b['g_ipc_cm_c1.eth_rx_count'] - a['g_ipc_cm_c1.eth_rx_count'],
                'rechazadas_antes': a['g_ipc_cm_c1.rx_errors'], 'tx_dsp_hil': h1['eth_count'] - h0['eth_count'],
                'latido': h1['eth_latido'] - h0['eth_latido'],
                    'src': b['g_ipc_cm_c1.src'], 'link': b['g_ipc_cm_c1.eth_link'],
                    'valores': {k: (ref[k], d.rd('cpu1', 'g_ipc_cm_c1.' + v)) for k,
                            v in {'p1': 'p_ref_pu[0]', 'q1': 'q_ref_pu[0]', 'id1': 'id_ref[0]',
                            'iq1': 'iq_ref[0]', 'p2': 'p_ref_pu[1]', 'q2': 'q_ref_pu[1]', 'id2': 'id_ref[1]',
                            'iq2': 'iq_ref[1]', 'vdc_ref': 'vdc_ref', 'eta': 'eta_ol', 'vd_ref': 'vd_ref[0]',
                            'vq_ref': 'vq_ref[0]'}.items()},
                    'estado': rd('eth_estado', 'eth_magic', 'eth_V1a', 'eth_V1b', 'eth_V1c', 'eth_V2a',
                            'eth_Vdc', 'eth_frec1', 'eth_frec2', 'eth_din', 'eth_src')}
        log('ETH', R['eth'])
        orders(flags=FSM)
        time.sleep(0.3)
        s0 = (rd('eth_st1'), rd('eth_st2'))
        i0 = d.rd('cpu1', 'g_ipc_cm_c1.eth_rx_ignored')
        orders(can_en=1)
        time.sleep(2)
        i1 = d.rd('cpu1', 'g_ipc_cm_c1.eth_rx_ignored')
        src = d.rd('cpu1', 'g_ipc_cm_c1.src')
        R['eth']['ready_por_eth'] = s0
        R['eth']['prioridad_can'] = {'ignoradas_2s': i1 - i0, 'src': src}
        orders(can_en=0)
        time.sleep(1)
        R['eth']['vuelve_eth'] = d.rd('cpu1', 'g_ipc_cm_c1.src')
        orders(eth_en=0, flags=0)
        log('prioridad', R['eth']['prioridad_can'], s0, R['eth']['vuelve_eth'])
    # ---------------------------------------------------------------- GPIO
    if 'gpio' in todo:
        orders(eth_en=0)
        g = R['gpio'] = {'in': {}, 'out': {}}
        base = (d.rd('cpu1', 'g_din'), d.rd('cpu1', 'g_drv_faults'))
        for do in DO_HIGH:
            hil.set_digital_output(do, swControl=True, value=0)
            time.sleep(0.05)
            g['in'][do] = (d.rd('cpu1', 'g_din'), d.rd('cpu1', 'g_drv_faults'))
            hil.set_digital_output(do, swControl=True, value=1)
        time.sleep(0.05)
        g['base'] = base
        g['fin'] = (d.rd('cpu1', 'g_din'), d.rd('cpu1', 'g_drv_faults'))
        reset_all()
        D = lambda *p: tuple(hil.read_digital_input(q) for q in p)
        g['out']['enables READY'] = D(19, 20)
        orders(flags=0)
        time.sleep(0.3)
        g['out']['enables OFF'] = D(19, 20)
        leds = [D(21, 22, 23, 24) for _ in range(40) if not time.sleep(0.05)]
        g['out']['leds_media'] = np.mean(leds, 0)
        reset_all()
        hil.set_digital_output(1, swControl=True, value=0)
        time.sleep(0.5)
        g['seta'] = {'estado': state(), 'g_estop': d.rd('cpu1', 'g_estop'), 'enables': D(19, 20)}
        hil.set_digital_output(1, swControl=True, value=1)
        log('GPIO', g)
    # ---------------------------------------------------------------- ADC
    if 'adc' in todo:
        # AO -> CH_xxx
        ch = {1: 2, 3: 4, 4: 5, 5: 6, 6: 7, 7: 0, 8: 1, 9: 8, 10: 9, 11: 10, 12: 11, 13: 12, 14: 13, 15: 18,
                16: 19}
        # Señal nula con offset programable: así la AO es una fuente de tensión continua
        for ao in ch:
            hil.set_analog_output(ao, 'const_0V', scaling=1000.0, offset=1.5)
        lv = [0.1, 0.5, 1.0, 1.5, 2.0, 2.5, 2.9]
        A = R['adc'] = {'v': lv, 'media': {}, 'std': {}, 'ovf': None}
        aos = list(ch)
        for v in lv:
            for ao in ch:
                hil.set_analog_output_offset(ao, v)
            time.sleep(0.05)
            for grp in (aos[:8], aos[8:]):
                for k, ao in enumerate(grp):
                    d.ev('cpu1', 'g_log.src[%d] = &g_phys[%d]' % (k, ch[ao]))
                d.ev('cpu1', 'g_log.trig = 0')
                d.ev('cpu1', 'g_log.dec = 1')
                d.ev('cpu1', 'g_log.done = 0')
                d.ev('cpu1', 'g_log.arm = 1')
                time.sleep(0.08)
                x = np.array(d.floats('cpu1', 0xE000, 8 * 250)).reshape(-1, 8)
                for k, ao in enumerate(grp):
                    q = ch[ao]
                    s, vo = (KI, OFS) if q < 8 else (KV, OFS) if q < 16 else (KVDC, 0.0) if q == 18 else (KI,
                            OFS)
                    # de A o V a tensión en el pin, deshaciendo la calibración nominal
                    u = x[:, k] / s + vo
                    A['media'].setdefault(ao, []).append(u.mean())
                    A['std'].setdefault(ao, []).append(u.std())
        A.update(C('g_adc_ovf', 'g_dma_late', 'g_dma_wait_max'))
        for ao in ch:
            p = np.polyfit(lv, A['media'][ao], 1)
            A.setdefault('ajuste', {})[ao] = (p[0], p[1], float(np.max(np.abs(np.polyval(p,
                    lv) - A['media'][ao]))))
        log('ADC ganancia/offset/no linealidad')
        [log('  AO%d %.5f %+.4f V  inl %.2f mV  ruido %.2f mV' % (ao, *A['ajuste'][ao][:2],
                1e3 * A['ajuste'][ao][2], 1e3 * max(A['std'][ao]))) for ao in ch]
    # ---------------------------------------------------------------- PWM
    if 'pwm' in todo:
        R['pwm'] = {}
        for model in ('io_a', 'io_b', 'io_c'):
            if model != 'io_a' or 'adc' in todo:
                off()
                d.quiet()
                prep(model)
                d.boot()
                time.sleep(2)
            reset_all()
            set_modes(1, 1)
            # Lazo abierto con eta = 0: todas las ramas al 50 %
            orders(eta=0.0, flags=FSM | AC1 | AC2)
            r1 = wait_state(1, RUN), wait_state(2, RUN)
            time.sleep(0.3)
            sig = [n for n in hil.get_analog_signals()[0] if n[:2] in ('r1', 'r2', 'r3', 'r4', 'r5', 'r6', 'r7',
                    'r8', 'f1', 'fs')]
            v = [rd(*sig) for _ in range(20) if not time.sleep(0.05)]
            R['pwm'][model] = {'marcha': r1, 'fallo': (fault(1), fault(2)),
                    'eta0': {n: (min(q[n] for q in v), float(np.mean([q[n] for q in v])),
                    max(q[n] for q in v)) for n in sig}}
            orders(eta=0.8)
            time.sleep(0.3)
            v = [rd(*sig) for _ in range(60) if not time.sleep(0.013)]
            R['pwm'][model]['eta08'] = {n: (min(q[n] for q in v), max(q[n] for q in v)) for n in sig}
            # 4 hilos: la rama de neutro (4 u 8) tambien conmuta
            if model != 'io_c':
                orders(flags=0, eta=0)
                time.sleep(0.3)
                for c in (0, 1):
                    d.ev('cpu1', 'g_cfg.conv[%d].wires = 4' % c)
                d.ev('cpu1', 'g_cfg.seq++')
                time.sleep(0.2)
                orders(flags=FSM)
                time.sleep(0.2)
                orders(flags=FSM | AC1 | AC2)
                r4 = wait_state(1, RUN), wait_state(2, RUN)
                time.sleep(0.3)
                v = [rd(*sig) for _ in range(20) if not time.sleep(0.05)]
                R['pwm'][model]['eta0_4h'] = {'marcha': r4, **{n: (min(q[n] for q in v),
                        float(np.mean([q[n] for q in v])), max(q[n] for q in v)) for n in sig}}
                log(model, '4 hilos', r4, {n: '%.7g' % R['pwm'][model]['eta0_4h'][n][1]
                        for n in sig if n[1] in '48'})
            log(model, r1, R['pwm'][model]['fallo'])
            [log('   ', n, *['%.7g' % z for z in R['pwm'][model]['eta0'][n]], '|',
                    *['%.6g' % z for z in R['pwm'][model]['eta08'][n]]) for n in sig]
            orders(flags=0, eta=0)
            time.sleep(0.2)
    # Cuentas de la portadora (10 ns) entre el disparo del ADC y la entrada en la ISR
    for k in (0, 1):
        d.ev('cpu1', 'g_sync_min[%d] = 0xFFFF' % k)
        d.ev('cpu1', 'g_sync_max[%d] = 0' % k)
    n0 = d.rd('cpu1', 'g_sync_n[0]'), d.rd('cpu1', 'g_sync_n[1]')
    time.sleep(5)
    R['sync'] = C('g_sync_min[0]', 'g_sync_max[0]', 'g_sync_min[1]', 'g_sync_max[1]', 'g_sync_n[0]',
            'g_sync_n[1]')
    R['sync']['n0'] = n0
    log('sync', R['sync'])
    R['fin'] = C('g_dma_late', 'g_dma_wait_max', 'g_adc_ovf', 'g_isr_cycles_max', 'g_isr_count')
finally:
    if d:
        d.quiet()
        d.close()
    off()
    save('t02_io_' + '_'.join(sys.argv[1:]) if sys.argv[1:] else 't02_io', R)
