"""T04. Por qué AO2 no llega al ADC: qué hay en el pin ADCINA1 (puente R26 del HIL DSP 180).

El DSP saca tensión por su DAC-B, que comparte pin con ADCINA1, y se mira en qué entrada
analógica del HIL aparece. En este banco sale por AI2: el puente está en esa posición.

Uso:       thpy t04_ao2.py
Necesita:  HIL101 en configuración 1; modelo io_a. Usa registros del DSP a mano.
Salida:    t04_ao2.json
Paso a paso a mano: tests/docs/guia_ensayos.pdf.
"""
from rig import *
from dsp import Dsp
d = Dsp(cores=('cpu1',))
R = {}
try:
    d.quiet()
    load('io_a')
    for ao in range(1, 17):
        hil.set_analog_output(ao, 'const_0V', scaling=1000.0, offset=1.5)
    ck(hil.start_simulation(), 'start')
    d.boot()
    time.sleep(1.5)
    A = int(d.ev('cpu1', '&g_raw[0]').split()[0], 0)
    adc = lambda: float(np.mean([(int(d.cmd('mem cpu1 0x%x 16 1' % (A + 3)).split()[0],
            16) & 0xFFFF) for _ in range(30)]) * 3.0 / 4096)
    ai = lambda: [round(float(np.mean([rd('HIL0 analog input %d' % k) for _ in range(20)])), 4) for k in (1, 2,
            3)]
    R['sin_dac'] = (adc(), ai())
    print('DAC apagado: ADCINA1 %.3f V, AI1..3' % R['sin_dac'][0], R['sin_dac'][1])
    # Con CPU1 parada y EALLOW: reloj de los DAC (PCLKCR16), referencia (DACCTL) y salida (DACOUTEN)
    d.cmd('halt cpu1')
    d.ev('cpu1', 'ST1 = ST1 | 0x40')
    d.ev('cpu1', '*(unsigned int *)0x5D342 = *(unsigned int *)0x5D342')
    d.ev('cpu1', '*(unsigned long *)0x5D342 = *(unsigned long *)0x5D342 | 0x70000')
    d.ev('cpu1', '*(unsigned int *)0x5C11 = 1')
    d.ev('cpu1', '*(unsigned int *)0x5C14 = 1')
    print('PCLKCR16', d.ev('cpu1', '*(unsigned long *)0x5D342'), 'DACCTL',
            d.ev('cpu1', '*(unsigned int *)0x5C11'), 'OUTEN', d.ev('cpu1', '*(unsigned int *)0x5C14'))
    R['con_dac'] = []
    for v in (0.5, 1.0, 2.0, 2.5):
        # DACVALS: 0..4095 para 0..3 V
        d.ev('cpu1', '*(unsigned int *)0x5C13 = %d' % round(v / 3.0 * 4096))
        d.cmd('run cpu1')
        time.sleep(0.2)
        r = (v, adc(), ai())
        R['con_dac'].append(r)
        print('DAC-B %.1f V -> ADCINA1 %.3f V, AI1..3' % (r[0], r[1]), r[2])
        d.cmd('halt cpu1')
        d.ev('cpu1', 'ST1 = ST1 | 0x40')
finally:
    d.quiet()
    d.close()
    off()
    save('t04_ao2', R)
