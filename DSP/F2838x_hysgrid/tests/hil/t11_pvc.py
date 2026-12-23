"""T11. Efecto de la regulación Q-V (PVC) en CC_PQ: reactiva con pvc_en = 1 y 0.

Explica por qué con la configuración por defecto (pvc_en = 1) la Q real puede no coincidir
con la consigna: fuera del +-2 % de tensión, el lazo Q-V suma la suya.

Uso:       thpy t11_pvc.py
Necesita:  HIL101 en configuración 3; modelo planta_red_1. P = 0.4 pu y Q = 0.2 pu.
Salida:    t11_pvc.json
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
from t05_ctrl import steady
d = Dsp(cores=('cpu1',))
R = {}
try:
    d.quiet()
    load('planta_red_1')
    plant_ao(lambda n: n)
    orders(Vdc_fuente=730, Vdc_on=1)
    ck(hil.start_simulation(), 'start')
    time.sleep(0.5)
    d.boot()
    time.sleep(2)
    for c, b in ((1, 'g_ctx1.mon'), (2, 'g_ipc_c2_c1.mon')):
        reset_all()
        set_modes(3 if c == 1 else 0, 3 if c == 2 else 0)
        orders(flags=FSM | (AC1 if c == 1 else AC2) | PREF, **{'p%d' % c: 0.4, 'q%d' % c: 0.2})
        time.sleep(1.5)
        for pvc in (1, 0):
            d.ev('cpu1', 'g_cfg.conv[%d].pvc_en = %d' % (c - 1, pvc))
            d.ev('cpu1', 'g_cfg.seq++')
            time.sleep(1.0)
            r = steady(c)[2]
            v = {e: float(np.mean([d.rd('cpu1', b + '.' + e) for _ in range(12)])) for e in ('vrms[0]',
                    'vrms[1]', 'vrms[2]', 'q_pvc_pu', 'q')}
            R['c%d_pvc%d' % (c, pvc)] = {'hil_Q': r['Q'], 'hil_V': [z[0] for z in r['V']], **v}
            print('conv', c, 'pvc', pvc, 'HIL V %s Q %.0f' % (['%.2f' % z[0] for z in r['V']], r['Q']),
                    {k: round(z, 4) for k, z in v.items()}, 'media DSP %.2f' % np.mean([v['vrms[%d]' % k]
                    for k in range(3)]), flush=True)
        orders(flags=FSM, p1=0, q1=0, p2=0, q2=0)
        time.sleep(0.4)
finally:
    d.quiet()
    d.close()
    off()
    save('t11_pvc', R)
