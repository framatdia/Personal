"""T03. Matriz de conexionado: qué canal del ADC se mueve con cada salida analógica.

Uso:       thpy t03_matriz.py
Necesita:  HIL101 en configuración 1; modelo io_a.
Correcto:  cada AO mueve sólo su canal (+1 V al pasar de 1.5 a 2.5 V); AO2, ninguno.
Salida:    t03_matriz.json (16 AO x 24 canales, en el orden de adc_ch_t de calib.h)
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
d = Dsp(cores=('cpu1',))
try:
    d.quiet()
    load('io_a')
    for ao in range(1, 17):
        hil.set_analog_output(ao, 'const_0V', scaling=1000.0, offset=1.5)
    ck(hil.start_simulation(), 'start')
    d.boot()
    time.sleep(1.5)
    # g_raw: cuentas del ADC de los 24 canales; media de 12 lecturas, en voltios
    def raw():
        x = [[int(q, 16) & 0xFFFF for q in d.cmd('mem cpu1 0x%x 16 24' % A).split()] for _ in range(12)]
        return np.mean(x, 0) * 3.0 / 4096
    A = int(d.ev('cpu1', '&g_raw[0]').split()[0], 0)
    b = raw()
    M = np.zeros((16, 24))
    for ao in range(1, 17):
        hil.set_analog_output_offset(ao, 2.5)
        time.sleep(0.05)
        M[ao - 1] = raw() - b
        hil.set_analog_output_offset(ao, 1.5)
        time.sleep(0.02)
    print('reposo (V):', np.round(b, 3))
    for ao in range(16):
        print('AO%-2d' % (ao + 1), {'ch%d' % k: round(v, 3) for k, v in enumerate(M[ao]) if abs(v) > 0.01})
    save('t03_matriz', {'reposo': b, 'M': M})
finally:
    d.quiet()
    d.close()
    off()
