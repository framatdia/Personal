"""Genera los paneles de HIL SCADA y los ajustes del HIL para repetir los ensayos a mano.

Uso:       thpy build_panels.py [panel | ajustes]      (sin nada, las dos cosas)
Escribe en tests/scada:
  io.cus, red.cus, isla.cus     paneles para los modelos io_*, planta_red_* y planta_isla_*
  <modelo>.runx                 ajustes: salidas analógicas (señal, escala, offset y límite de
                                0-3 V), salidas digitales y fuentes
Los ajustes necesitan el HIL101 conectado, con la configuración del modelo (1 o 3): sólo se
regeneran los de los modelos que corresponden a la que tenga puesta.

Los paneles se pueden retocar en HIL SCADA, pero los cambios se pierden al volver a ejecutar
este script. Cómo se usan: tests/docs/guia_ensayos.pdf.
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import thcc
thcc.use()
from typhoon.api.scada import panel
import typhoon.api.scada.const as K

OUT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'scada'))
os.makedirs(OUT, exist_ok=True)

# ---- Código común a todos los mandos del panel (se ejecuta al arrancar la simulación) ----
INIT = '''global HABILITAR, MARCHA1, MARCHA2, CON_P, RESET, ESTADOS, FALLOS, COLOR, orden
global consigna, flags, consignas_a_cero, preparar, estado
# Bits de la palabra de órdenes (CMF_xxx, common/ipc_shared.h)
HABILITAR, MARCHA1, MARCHA2, CON_P, RESET = 1, 2, 4, 16, 64
ESTADOS = {0: 'OFF', 1: 'READY', 2: 'RUN', 3: 'FAULT'}
FALLOS = {0: '-', 1: '1 sobrecorriente', 2: '2 subtensión AC', 3: '3 sobretensión AC', 4: '4 subfrecuencia',
          5: '5 sobrefrecuencia', 6: '6 driver', 7: '7 subtensión DC', 8: '8 sobretensión DC',
          9: '9 disparo por hardware', 10: '10 sin comunicación', 11: '11 CPU2', 12: '12 seta', 13: '13 configuración'}
COLOR = {0: 'black', 1: 'blue', 2: 'green', 3: 'red'}
orden = {'flags': 0}

def consigna(nombre, valor):
    hil.set_scada_input_value(nombre, valor)

def flags(valor):
    orden['flags'] = valor
    consigna('flags', valor)

def consignas_a_cero():
    for n in ('p1', 'q1', 'id1', 'iq1', 'p2', 'q2', 'id2', 'iq2', 'vdc_ref', 'eta', 'vd_ref', 'vq_ref'):
        consigna(n, 0)
        panel.set_property_value(panel.get_widget_by_fqn('Consignas.' + n), 'widget_value', 0)

def preparar():
    # Para, pone las consignas a 0, rearma y deja los dos convertidores en READY
    consigna('can_en', 1)
    panel.set_property_value(panel.get_widget_by_fqn('Órdenes.can_en'), 'widget_value', True)
    flags(0)
    consignas_a_cero()
    hil.wait_sec(0.3)
    flags(RESET)
    hil.wait_sec(0.3)
    flags(0)
    hil.wait_sec(0.2)
    flags(HABILITAR)

def estado(c):
    e = int(hil.read_analog_signal('can_estados'))
    return e & 15 if c == 1 else e >> 4
'''


def macro(tipo, padre, nombre, x, y, codigo, w=None, h=32, **pr):
    """Mando con el código que se ejecuta al usarlo"""
    m = panel.create_widget(tipo, padre, nombre, [x, y])
    if w:
        panel.set_property_value(m, K.PROP_SIZE, [w, h])
    panel.set_property_value(m, K.PROP_ON_USE, codigo)
    for k, v in pr.items():
        panel.set_property_value(m, k, v)
    return m


def grupo(nombre, x, y, w, h):
    g = panel.create_widget(K.WT_GROUP, None, nombre, [x, y])
    panel.set_property_value(g, K.PROP_SIZE, [w, h])
    return g


def caja(padre, nombre, x, y, codigo=None, w=136, inicio=None):
    """Caja numérica. Por defecto escribe la SCADA Input del mismo nombre."""
    m = macro(K.WT_TEXT_MACRO, padre, nombre, x, y, codigo or "consigna('%s', inputValue)" % nombre, w)
    panel.set_property_value(m, K.PROP_WIDGET_VALUE, 0.0 if inicio is None else inicio)
    if inicio is not None:
        panel.set_property_value(m, K.PROP_ON_START_ENABLED, True)
        panel.set_property_value(m, K.PROP_ON_START, "consigna('%s', %r)\nwidgetValue = %r" % (nombre, inicio, inicio))
    return m


def valor(padre, nombre, x, y, senal, unidad='', escala=1.0, dec=2):
    d = panel.create_widget(K.WT_DIGITAL, padre, nombre, [x, y])
    for p, v in ((K.PROP_SIZE, [144, 56]), (K.PROP_DATA_TYPE, 'Analog signal'), (K.PROP_SIGNALS, senal),
                 (K.PROP_AUTO_UNIT, False), (K.PROP_UNIT, unidad), (K.PROP_SCALING_FACTOR, escala),
                 (K.PROP_DECIMALS, dec), (K.PROP_UPDATE_RATE, 500)):
        panel.set_property_value(d, p, v)


def texto(padre, nombre, x, y, expresion, color="'black'", w=168):
    d = panel.create_widget(K.WT_TEXT, padre, nombre, [x, y])
    panel.set_property_value(d, K.PROP_SIZE, [w, 56])
    panel.set_property_value(d, K.PROP_EXPRESSION,
                             "displayValue = {'text': %s, 'text_color': %s}" % (expresion, color))
    panel.set_property_value(d, K.PROP_UPDATE_RATE, 500)


# Modos de control, con el número delante: es lo que se manda por CAN
MODOS = ['0 (no cambiar)', '1 OPEN_LOOP', '2 CC_DQ', '3 CC_PQ', '4 PI_VSG_CC', '8 CC_AB', '10 VC_DQ', '11 STATCOM',
         '12 S_OL', '13 S_VC', '14 S_CC', '15 PI_VSG_VC', '16 PI_VSG_OL']


def comun():
    """Órdenes, consignas, estado y medidas: igual en los tres paneles"""
    panel.create_new_panel()
    g = grupo('Órdenes', 16, 16, 848, 136)
    B = K.WT_BUTTON_MACRO
    marcha = "flags(orden['flags'] | HABILITAR | %s | CON_P)"
    macro(B, g, 'Preparar (READY)', 16, 16, 'preparar()', 168)
    macro(B, g, 'Marcha 1', 192, 16, marcha % 'MARCHA1', 112)
    macro(B, g, 'Marcha 2', 312, 16, marcha % 'MARCHA2', 112)
    macro(B, g, 'Marcha 1 y 2', 432, 16, marcha % 'MARCHA1 | MARCHA2', 136)
    macro(B, g, 'Parar', 576, 16, 'flags(HABILITAR)', 96)
    macro(B, g, 'OFF', 680, 16, 'flags(0)', 88)
    for c in (1, 2):
        macro(K.WT_COMBO_MACRO, g, 'modo%d' % c, 16 + 216 * (c - 1), 56,
              "consigna('modo%d', int(inputValue.split()[0]))" % c, 200, **{K.PROP_COMBO_VALUES: MODOS})
    for k, n in enumerate(('can_en', 'eth_en')):
        macro(K.WT_CHECKBOX_MACRO, g, n, 464 + 112 * k, 56, "consigna('%s', 1 if inputValue else 0)" % n, 96)

    g = grupo('Consignas', 16, 168, 848, 136)
    for k, n in enumerate(('p1', 'q1', 'id1', 'iq1', 'vdc_ref', 'eta', 'p2', 'q2', 'id2', 'iq2', 'vd_ref', 'vq_ref')):
        caja(g, n, 16 + 136 * (k % 6), 16 + 40 * (k // 6))

    g = grupo('Estado', 16, 320, 848, 176)
    for c in (1, 2):
        y = 16 + 64 * (c - 1)
        texto(g, 'Convertidor %d' % c, 16, y, 'ESTADOS.get(estado(%d), "?")' % c, 'COLOR.get(estado(%d), "black")' % c, w=200)
        texto(g, 'Fallo %d' % c, 232, y, 'FALLOS.get(int(hil.read_analog_signal("can_fallo%d")), "?")' % c, w=264)
        texto(g, 'No listo %d' % c, 512, y, 'FALLOS.get(int(hil.read_analog_signal("can_nolisto%d")), "?")' % c, w=264)

    g = grupo('Medidas del DSP (por CAN)', 16, 512, 848, 176)
    for c in (1, 2):
        for k, (n, u, e, dc) in enumerate((('P', 'kW', 20.0, 2), ('Q', 'kvar', 20.0, 2), ('f', 'Hz', 1.0, 2), ('V', 'V', 1.0, 1))):
            valor(g, '%s%d' % (n, c), 16 + 152 * k, 16 + 64 * (c - 1), 'can_%s%d' % (n, c), u, e, dc)
    valor(g, 'Vdc', 624, 16, 'can_Vdc', 'V', 1.0, 1)
    valor(g, 'latido', 624, 80, 'can_latido', '', 1.0, 0)


def captura(senales, t, fs, osc=None, x=880, y=16):
    """Captura y osciloscopio (máx. 8 señales) con las señales ya puestas: [(nombre, tipo, ventana)]"""
    c = panel.create_widget(K.WT_CAPTURE_SCOPE, None, 'Captura', [x, y])
    sen = lambda lista: [{'Name': n, 'Type': ti, 'Viewports': [v]} for n, ti, v in lista]
    L, osc = sen(senales), sen(osc or [])
    for p, v in ((K.PROP_CS_CAPTURE_SIGNALS, L), (K.PROP_CS_CAPTURE_TIME_INTERVAL, t), (K.PROP_CS_CAPTURE_SAMPLE_RATE, fs),
                 (K.PROP_CS_CAPTURE_LAYOUT, 'Vertical'), (K.PROP_CS_CAPTURE_LEGEND, True), (K.PROP_CS_SCOPE_SIGNALS, osc or L[:8]),
                 (K.PROP_CS_SCOPE_TIME_BASE, 0.005), (K.PROP_CS_SCOPE_LAYOUT, 'Vertical')):
        panel.set_property_value(c, p, v)
    return c


def guarda(nombre, init=INIT):
    """Guarda el panel y le pone el código de inicialización, que la API no deja escribir"""
    f = os.path.join(OUT, nombre + '.cus')
    panel.save_panel_as(f)
    s = open(f, encoding='utf-8', newline='').read()
    a = s.index('<![CDATA[', s.index('<initialization_code>')) + 9
    s = s[:a] + init + s[s.index(']]>', a):]
    open(f, 'w', encoding='utf-8', newline='').write(s)
    print('panel', f)


def planta(red):
    comun()
    g = grupo('Bus de continua', 1016, 16, 344, 96)
    caja(g, 'Vdc_fuente', 16, 16, w=168, inicio=730.0)
    caja(g, 'Vdc_on', 192, 16, inicio=1.0)
    captura([('%s%d%s' % (s, c, f), 'Analog', {'V1': 1, 'I1': 2, 'V2': 3, 'I2': 4}['%s%d' % (s, c)])
             for c in (1, 2) for s in 'VI' for f in 'abc'], 0.2, 100000.0,
            [('V1a', 'Analog', 1), ('V2a', 'Analog', 1)] + [('I%d%s' % (c, f), 'Analog', c + 1) for c in (1, 2) for f in 'abc'])
    g = grupo('Bus medido en la planta', 880, 512, 480, 112)
    valor(g, 'Vdc planta', 16, 16, 'Vdc', 'V', 1.0, 1)
    valor(g, 'I fuente', 176, 16, 'Ifuente', 'A', 1.0, 2)
    if red:
        # Red de cada convertidor: valores guardados en "red" y aplicados con el botón
        for c in (1, 2):
            g = grupo('Red %d' % c, 880, 152 + 152 * (c - 1), 480, 136)
            for k, (n, v) in enumerate((('V (rms)', 230.0), ('f (Hz)', 50.0), ('rampa (s)', 0.0))):
                caja(g, n, 16 + 152 * k, 16, '# Se aplica con el botón', w=144)
                w = panel.get_widget_by_fqn('Red %d.%s' % (c, n))
                panel.set_property_value(w, K.PROP_WIDGET_VALUE, v)
            lee = ''.join("%s = panel.get_property_value(panel.get_widget_by_fqn('Red %d.%s'), 'widget_value')\n" % (a, c, n)
                          for a, n in (('v', 'V (rms)'), ('f', 'f (Hz)'), ('r', 'rampa (s)')))
            pon = "hil.set_source_sine_waveform('Vred%d', rms=%s, frequency=%s, phase=0, ramp_time=%s%s)"
            macro(K.WT_BUTTON_MACRO, g, 'Aplicar', 16, 56, lee + pon % (c, 'v', 'f', 'r', ''), 104)
            macro(K.WT_BUTTON_MACRO, g, 'Red nominal', 128, 56, pon % (c, 230, 50, 0, ''), 136)
            macro(K.WT_BUTTON_MACRO, g, '3er armónico 2 %', 272, 56, pon % (c, 230, 50, 0, ', harmonics_pu=[(3, 0.02, 0)]'), 168)
    guarda('red' if red else 'isla')


def io():
    from rig import AO, ao_scale
    comun()
    captura([('sa', 'Analog', 1)] + [('HIL0 digital input %d' % k, 'Digital', 2 + i // 4) for i, k in
            enumerate((1, 7, 2, 8, 3, 9, 4, 10))], 0.06, 1000000.0)
    # Entradas digitales del DSP: activas a nivel bajo
    g = grupo('Entradas digitales (marcar = activar)', 1016, 16, 456, 152)
    L = [('Seta', 1)] + [('Fallo rama %d' % (k + 1), d) for k, d in enumerate((5, 6, 7, 8, 13, 14, 15, 16))]
    for k, (n, d) in enumerate(L):
        macro(K.WT_CHECKBOX_MACRO, g, n, 16 + 144 * (k % 3), 16 + 32 * (k // 3),
              'hil.set_digital_output(%d, swControl=True, value=0 if inputValue else 1)' % d, 136)
    # Protecciones: la "corriente" es la fuente sa sacada por la AO del canal elegido
    esc = {n: (ch,) + ao_scale(n) for ch, n in AO.items()}
    g = grupo('Protecciones', 880, 184, 656, 136)
    macro(K.WT_COMBO_MACRO, g, 'Canal', 16, 16, "hil.set_source_sine_waveform('F_sa', rms=0, frequency=1000)\n"
          "E = %r\nfor n, (ch, k, o) in E.items():\n"
          "    hil.set_analog_output(ch, 'sa' if n == inputValue else 'cte' if n == 'Vdc' else 'const_0V', scaling=k, offset=o)"
          % esc, 144, **{K.PROP_COMBO_VALUES: [n for n in esc if n[0] == 'I']})
    B = K.WT_BUTTON_MACRO
    for k, (n, i, f) in enumerate((('37,5 A a 1 kHz', 37.5, 1000), ('34,6 A a 50 Hz', 34.6, 50), ('0 A', 0.0, 1000))):
        macro(B, g, n, 176 + 152 * k, 16, "hil.set_source_sine_waveform('F_sa', rms=%r, frequency=%d)" % (i / 2 ** 0.5, f), 144)
    for k, v in enumerate((750, 780, 880)):
        macro(B, g, 'Bus a %d V' % v, 176 + 152 * k, 56, "hil.set_source_constant_value('F_cte', %d)" % v, 144)
    # Tensión continua en los pines, para el ADC
    g = grupo('Tensión en los pines del ADC', 880, 336, 656, 96)
    macro(B, g, 'Todas a 1,5 V', 16, 16, "for ch in range(1, 17):\n"
          "    hil.set_analog_output(ch, 'const_0V', scaling=1000.0, offset=1.5)", 144)
    macro(K.WT_COMBO_MACRO, g, 'AO', 176, 16, 'pass', 104, **{K.PROP_COMBO_VALUES: [str(k) for k in range(1, 17)]})
    macro(K.WT_TEXT_MACRO, g, 'Tensión (V)', 296, 16,
          "ao = int(panel.get_property_value(panel.get_widget_by_fqn('Tensión en los pines del ADC.AO'), 'widget_value'))\n"
          "hil.set_analog_output_offset(ao, min(max(inputValue, 0.0), 3.0))", 200)
    # Analizadores de PWM: las señales cambian con el modelo (io_a, io_b, io_c)
    g = grupo('Analizadores de PWM', 880, 448, 656, 176)
    for k in range(4):
        texto(g, 'Analizador %d' % (k + 1), 16 + 316 * (k % 2), 16 + 64 * (k // 2), 'pwm_txt(%d)' % k, w=304)
    guarda('io', 'global pwm_txt\n' + INIT + '''
def pwm_txt(k):
    # Frecuencia, ciclo de trabajo y tiempo muerto (io_a, io_b) o desfase (io_c) del analizador k
    s = hil.get_analog_signals()
    s = s[0] if isinstance(s[0], (list, tuple)) else s
    L = sorted(n[:-8] for n in s if n.endswith('_freq[0]'))
    if k >= len(L):
        return '-'
    r = lambda n: hil.read_analog_signal(L[k] + n)
    fin = ('desfase %.4f' % r('_phase_shift')) if L[k] + '_phase_shift' in s else ('tm %.2f us' % (1e6 * r('_min_dead_time[0]')))
    return '%s: %.0f Hz  %.3f  %s' % (L[k], r('_freq[0]'), r('_duty_cycle[0]'), fin)
''')


def ajustes():
    """Deja el HIL como lo dejan los scripts antes de cada ensayo y guarda los ajustes."""
    import rig
    import typhoon.api.hil as hil
    import hil_config
    cfg = hil_config.wait()['configuration']
    L = {1: ('io_a', 'io_b', 'io_c'), 3: ('planta_red_1', 'planta_red_2', 'planta_isla_1', 'planta_isla_2')}.get(cfg, ())
    io_ = {'V1a': 'sa', 'V1b': 'sb', 'V1c': 'sc', 'V2a': 'sa', 'V2b': 'sb', 'V2c': 'sc', 'Vdc': 'cte'}
    for m in L:
        rig.load(m)
        rig.plant_ao((lambda n: io_.get(n) or 'const_0V') if cfg == 1 else (lambda n: n))
        f = os.path.join(OUT, m + '.runx')
        print('ajustes', f, hil.save_settings_file(f))


if __name__ == '__main__':
    todo = sys.argv[1:] or ['panel', 'ajustes']
    if 'panel' in todo:
        planta(True)
        planta(False)
        io()
    if 'ajustes' in todo:
        ajustes()
