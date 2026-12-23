"""T01. Arranque, reloj interno y frecuencia de la interrupción de control.

Uso:       thpy t01_dsp.py [segundos de cuenta, por defecto 40]
Necesita:  sólo la controlCARD (no usa el HIL).
Correcto:  10 de 10 arranques; CLKSRCCTL1 = 0 (INTOSC2); ISR a 20 kHz +-1 %.
Salida:    t01_dsp.json
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
import sys, os, time, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dsp import Dsp, ROOT
R = {}
d = Dsp(cores=('cpu1',))
def ev(l):
    return {e: d.rd('cpu1', e) for e in l}
def r32(a):
    """Registro de 32 bits por su dirección (en palabras de 16 bits)"""
    w = d.cmd('mem cpu1 0x%x 16 2' % a).split()
    return (int(w[1], 16) & 0xFFFF) << 16 | (int(w[0], 16) & 0xFFFF)
S = ['g_isr_count', 'g_ipc_c2_c1.seq_done', 'g_ipc_c2_c1.heartbeat', 'g_cpu2_boot_ok', 'g_cpu2_dead',
        'g_ipc_c1_cm.heartbeat',
     'g_isr_cycles', 'g_isr_cycles_max', 'g_ipc_c2_c1.isr_cycles', 'g_dma_late', 'g_dma_wait_max', 'g_adc_ovf',
             'g_estop', 'g_fsm1.state', 'g_ipc_c2_c1.state', 'g_ipc_cm_c1.eth_link']
try:
    R['PARTIDH'], R['REVID'] = hex(r32(0x5D00A)), hex(r32(0x5D00C))
    a = []
    # 10 arranques desde reset
    for i in range(10):
        d.boot()
        time.sleep(0.8)
        v = ev(['g_isr_count', 'g_ipc_c2_c1.seq_done', 'g_cpu2_boot_ok', 'g_cpu2_dead',
                'g_ipc_c2_c1.heartbeat'])
        a.append(v)
    R['arranques'] = a
    print('arranques ok:', sum(v['g_cpu2_boot_ok'] == 1 and v['g_cpu2_dead'] == 0
            and v['g_ipc_c2_c1.seq_done'] > 1000 for v in a), 'de', len(a))
    B = 0x5D200             # CLKCFG_BASE: registros de reloj
    R['reg'] = {n: hex(r32(B + o)) for n, o in (('CLKSRCCTL1', 0x8), ('CLKSRCCTL2', 0xA), ('SYSPLLCTL1', 0xE),
            ('SYSPLLMULT', 0x14), ('SYSPLLSTS', 0x16),
                ('AUXPLLCTL1', 0x18), ('AUXPLLMULT', 0x1E), ('AUXPLLSTS', 0x20), ('SYSCLKDIVSEL', 0x22),
                        ('MCDCR', 0x2E))}
    print(R['reg'])
    # Frecuencia contra el reloj del PC (compensa la latencia con el punto medio de cada lectura)
    def stamp():
        b = None
        for _ in range(15):
            t0 = time.perf_counter()
            n = d.rd('cpu1', 'g_isr_count')
            t1 = time.perf_counter()
            if b is None or t1 - t0 < b[2]:
                b = ((t0 + t1) / 2, n, t1 - t0)
        return b
    p = stamp()
    time.sleep(float(sys.argv[1]) if len(sys.argv) > 1 else 40)
    q = stamp()
    f = (q[1] - p[1]) / (q[0] - p[0])
    err = (p[2] + q[2]) / 2 / (q[0] - p[0])
    R['f_isr'] = f
    R['f_isr_inc_ppm'] = err * 1e6
    print('ISR %.2f Hz  (%.0f ppm respecto a 20 kHz, +-%.0f ppm de lectura)' % (f, (f / 20000 - 1) * 1e6,
            err * 1e6))
    # Contadores que tienen que seguir a 0: g_dma_late, g_adc_ovf, g_cpu2_dead
    R['final'] = ev(S)
    print(R['final'])
finally:
    d.close()
json.dump(R, open(os.path.join(ROOT, 'tests', 'results', 't01_dsp.json'), 'w'), indent=1)
