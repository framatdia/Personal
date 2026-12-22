"""Reset de todo el dispositivo (SIMRESET.XRSn) y arranque desde flash con el depurador soltado: se comprueba por CAN
y Ethernet. El modo de arranque se da por RAM (ruta de emulacion) porque en la controlCARD los pines GPIO72/84 estan a 0."""
from rig import *
from dsp import Dsp
R = []; d = Dsp(cores=('cpu1',)); d.quiet(); load('io_a'); plant_ao(lambda n: 'cte' if n == 'Vdc' else 'const_0V'); ck(hil.start_simulation(), 'start'); d.boot(); time.sleep(3)
try:
    for k in range(3):
        a = rd('can_latido', 'rx_ST_cnt', 'eth_count')
        d.cmd('halt cpu1'); d.ev('cpu1', '*(unsigned long *)0xD00 = 0x5AFFFFFF'); d.ev('cpu1', '*(unsigned long *)0xD04 = 3'); d.ev('cpu1', 'ST1 = ST1 | 0x40')
        try: d.ev('cpu1', '*(unsigned long *)0x5D370 = 0xA5A50002')      # SIMRESET.XRSn
        except Exception as e: print('  (depurador:', str(e)[:80], ')')
        try: d.cmd('run cpu1')
        except Exception as e: print('  (run:', str(e)[:80], ')')
        d.close(); time.sleep(4); b = rd('can_latido', 'rx_ST_cnt', 'eth_count'); time.sleep(1); c = rd('can_latido', 'rx_ST_cnt', 'eth_count'); reset_all(); s = state(); orders(flags=0); time.sleep(0.2)
        R.append({'antes': a, 'tras_4s': b, 'tras_5s': c, 'READY': s}); print(k, R[-1], flush=True); d = Dsp(cores=('cpu1',))
finally:
    d.quiet(); d.close(); off(); save('t10_arranque', R)
