"""T10. Arranque desde flash con el depurador soltado: se comprueba por CAN y Ethernet.

Se reinicia el dispositivo entero (SIMRESET.XRSn) y se cierra el depurador. El modo de
arranque se da por RAM (ruta de emulación) porque el interruptor de la controlCARD tiene
los pines GPIO72 y GPIO84 a 0; con los dos a 1 arranca de flash sin ayuda.

Uso:       thpy t10_arranque.py
Necesita:  HIL101 en configuración 1; modelo io_a.
Correcto:  el latido avanza sin depurador y el armario llega a READY por CAN.
Salida:    t10_arranque.json
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
R = []
d = Dsp(cores=('cpu1',))
d.quiet()
load('io_a')
plant_ao(lambda n: 'cte' if n == 'Vdc' else 'const_0V')
ck(hil.start_simulation(), 'start')
d.boot()
time.sleep(3)
try:
    for k in range(3):
        a = rd('can_latido', 'rx_ST_cnt', 'eth_count')
        d.cmd('halt cpu1')
        d.ev('cpu1', '*(unsigned long *)0xD00 = 0x5AFFFFFF')
        d.ev('cpu1', '*(unsigned long *)0xD04 = 3')
        d.ev('cpu1', 'ST1 = ST1 | 0x40')
        # SIMRESET.XRSn
        try:
            d.ev('cpu1', '*(unsigned long *)0x5D370 = 0xA5A50002')
        except Exception as e:
            print('  (depurador:', str(e)[:80], ')')
        try:
            d.cmd('run cpu1')
        except Exception as e:
            print('  (run:', str(e)[:80], ')')
        d.close()
        time.sleep(4)
        b = rd('can_latido', 'rx_ST_cnt', 'eth_count')
        time.sleep(1)
        c = rd('can_latido', 'rx_ST_cnt', 'eth_count')
        reset_all()
        s = state()
        orders(flags=0)
        time.sleep(0.2)
        R.append({'antes': a, 'tras_4s': b, 'tras_5s': c, 'READY': s})
        print(k, R[-1], flush=True)
        d = Dsp(cores=('cpu1',))
finally:
    d.quiet()
    d.close()
    off()
    save('t10_arranque', R)
