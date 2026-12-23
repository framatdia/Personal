"""Genera y compila los modelos de Typhoon de los ensayos (HIL101).

  io_a / io_b : E/S y comunicaciones (Pro 1: tiene analizadores de PWM).
                io_a mide las ramas 1-4, io_b las 5-8 e io_c el desfase entre
                portadoras de los dos nucleos y la salida de sincronismo.
  planta_red  : dos convertidores con LCL, bus de continua comun y una red en cada uno
                (Pro 3). El numero final es el convertidor que tiene las 4 ramas.
  planta_isla : lo mismo con una carga resistiva en lugar de cada red.

Uso:  thpy build_models.py [io_a io_b io_c planta_red_1 planta_red_2 planta_isla_1 planta_isla_2]
Escribe tests/models/<modelo>.tse y "<modelo> Target files" (no estan en git).

Para cambiar la planta: los valores estan en set_model_init_code, dentro de build_plant().
Los .tse tambien se pueden abrir, cambiar y compilar a mano en el Schematic Editor, pero esos
cambios se pierden al volver a ejecutar este script.
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import thcc
thcc.use()
from typhoon.api.schematic_editor import SchematicAPI, const
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'models')
os.makedirs(OUT, exist_ok=True)
# identificador de configuracion del HIL101
CONF = {'Pro 1': 1, 'Pro 3': int(os.environ.get('PLANTA_CONF', '3'))}

TS_COM = '1e-3'
# DI del HIL <- PWM del DSP (HIL DSP 180): rama k -> (superior, inferior)
DI_LEG = {1: (1, 7), 2: (2, 8), 3: (3, 9), 4: (4, 10), 5: (5, 11), 6: (6, 12), 7: (14, 16), 8: (13, 15)}

m = SchematicAPI()

# Crea un componente de la biblioteca core con sus propiedades
def comp(t, name, x, y, rot='up', parent=None, **pr):
    c = m.create_component('core/' + t, name=name, parent=parent, position=(7000 + x, 7000 + y), rotation=rot)
    for k, v in pr.items():
        m.set_property_value(m.prop(c, k), v)
    return c

def cfun(name, x, y, inp, out, **pr):
    """C function: inp/out = [(tipo, nombre, dimension)]"""
    j = lambda L, v: ';'.join(v(t) for t in L)
    p = {}
    for w, L in (('input', inp), ('output', out)):
        p[w + '_terminals'] = ''.join('%s %s;' % (t[0], t[1]) for t in L)
        p[w + '_terminals_dimensions'] = j(L, lambda t: str(t[2]) if len(t) > 2 else 'inherit')
        p[w + '_terminals_show_labels'] = j(L, lambda t: 'True')
        p[w + '_terminals_feedthrough'] = j(L, lambda t: 'True')
    c = m.create_component('core/C function', name=name, position=(7000 + x, 7000 + y))
    m.set_property_values(c, p)
    m.set_property_value(m.prop(c, 'refresh'), 'x')
    for k, v in pr.items():
        m.set_property_value(m.prop(c, k), v)
    return c

def T(c, t):
    return m.term(c, t)
def wire(a, b):
    m.create_connection(a, b)

def net(name, terms, x=None, y=None):
    """Une varios terminales por etiqueta (una por terminal)."""
    if len(terms) == 2:
        wire(*terms)
        return
    j = m.create_junction(name='J ' + name, kind='pe', position=(7000 + x, 7000 + y))
    for t in terms:
        wire(t, j)

def sigs(lst):
    """Descripción de las señales de una trama CAN, en orden: [(nombre, bits, tipo, escala)]"""
    out, bit = [], 0
    for n, l, ty, sc in lst:
        out.append({'name': n, 'start_bit': str(bit), 'length': str(l), 'byte_order': 'Little Endian',
                'data_type': ty,
                    'mux_type': 'None', 'mux_val': '', 'scale': str(sc), 'offset': '', 'min': '', 'max': '',
                            'unit': ''})
        bit += l
    return str(out)

# Tramas del armario. Tienen que coincidir con cm/can_proto.h
CMD = [('flags', 16, 'uint', 1), ('modo1', 8, 'uint', 1), ('modo2', 8, 'uint', 1)]
REF = lambda k: [('p%d' % k, 16, 'int', 0.001), ('q%d' % k, 16, 'int', 0.001), ('id%d' % k, 16, 'int', 0.01),
        ('iq%d' % k, 16, 'int', 0.01)]
AUX = [('vdc_ref', 16, 'int', 0.1), ('eta', 16, 'int', 0.001), ('vd_ref', 16, 'int', 0.1),
        ('vq_ref', 16, 'int', 0.1)]
ST = [('estados', 8, 'uint', 1), ('fallo1', 8, 'uint', 1), ('fallo2', 8, 'uint', 1), ('din', 8, 'uint', 1),
      ('nolisto1', 8, 'uint', 1), ('nolisto2', 8, 'uint', 1), ('latido', 16, 'uint', 1)]
MED = lambda k: [('P%d' % k, 16, 'int', 0.001), ('Q%d' % k, 16, 'int', 0.001), ('f%d' % k, 16, 'int', 0.01),
        ('V%d' % k, 16, 'int', 0.1)]
DC = [('Vdc', 16, 'int', 0.1), ('Vdc2', 16, 'int', 0.1), ('Idc1', 16, 'int', 0.01), ('Idc2', 16, 'int', 0.01)]

def comms(can, eth_port, x0=0, y0=0):
    """Maestro CAN + Ethernet: consignas desde SCADA Inputs, estado a Probes."""
    names = ['flags', 'modo1', 'modo2', 'p1', 'q1', 'p2', 'q2', 'id1', 'iq1', 'id2', 'iq2', 'vdc_ref', 'eta',
            'vd_ref', 'vq_ref']
    S = {}
    for i, n in enumerate(names + ['can_en', 'eth_en']):
        u = n in ('flags', 'modo1', 'modo2')
        S[n] = comp('SCADA Input', n, x0, y0 + 64 * i, execution_rate=TS_COM,
                signal_type='uint' if u else 'real', def_value='0', **(dict(min='0', max='65535') if u else {}))
    # CAN: una trama de cada cada 10 ms mientras can_en = 1 (el evento es un cambio)
    ev = cfun('evento CAN', x0 + 250, y0 + 64 * 15, [('real', 'en')], [('uint', 'ev', 1)],
              global_variables='int n;uint e;', init_fnc='n = 0; e = 0;', output_fnc='ev = e;',
              update_fnc='if (en > 0.5) { n++; if (n >= 10) { n = 0; e = e + 1; } }', execution_rate='inherit')
    wire(T(S['can_en'], 'out'), T(ev, 'en'))
    su = comp('CAN Bus Setup', 'CAN Setup', x0 + 900, y0 - 200, execution_rate=TS_COM,
              can1_baud_rate='1000000', can2_baud_rate='1000000', can1_er=TS_COM, can2_er=TS_COM)
    for i, t in enumerate(('out', 'out1')):
        p = comp('Probe', 'can%d_estado' % (i + 1), x0 + 1100, y0 - 220 + 40 * i)
        wire(T(su, t), T(p, 'in'))
    for i, (idn, nm, s) in enumerate([(0x100, 'CMD', CMD), (0x101, 'REF1', REF(1)), (0x102, 'REF2', REF(2)),
            (0x103, 'AUX', AUX)]):
        c = comp('CAN Bus Send', 'Tx ' + nm, x0 + 550, y0 + 200 * i, can_controller=can,
                identifier_value=str(idn),
                 data_length='8', transmit_type="{'On event': True, 'On timer': False}", signals=sigs(s))
        for n, *_ in s:
            wire(T(S[n], 'out'), T(c, n))
        wire(T(ev, 'ev'), T(c, 'event'))
    for i, (idn, nm, s) in enumerate([(0x108, 'ST', ST), (0x109, 'M1', MED(1)), (0x10A, 'M2', MED(2)),
            (0x10B, 'DC', DC)]):
        c = comp('CAN Bus Receive', 'Rx ' + nm, x0 + 900, y0 + 260 * i, can_controller=can,
                identifier_value=str(idn),
                 data_length='8', signals=sigs(s), execution_rate=TS_COM)
        for k, n in enumerate([q[0] for q in s] + ['rcv_cnt']):
            p = comp('Probe', ('rx_%s_cnt' % nm) if n == 'rcv_cnt' else 'can_' + n, x0 + 1100,
                    y0 + 260 * i + 32 * k - 100)
            wire(T(c, n), T(p, 'in'))
    # Ethernet Variable Exchange (UDP). Con eth_en = 0 la clave va a 0 y el DSP descarta la trama
    es = comp('ETH VE Setup', 'ETH Setup', x0 + 1500, y0 - 200, ip_addr='192.168.0.10',
            subnet_mask='255.255.255.0',
              eth_port=str(eth_port), execution_rate=TS_COM)
    p = comp('Probe', 'eth_estado', x0 + 1650, y0 - 200)
    wire(T(es, 'out'), T(p, 'in'))
    u = "{'signal_name': '%s', 'signal_type': 'variable', 'signal_value': 'From input port', 'data_type': '%s', 'length': '4', 'endianess': 'little_endian', 'dimension': '%d'}"
    pk = cfun('empaqueta', x0 + 1300, y0 + 400, [('uint' if n in ('flags', 'modo1', 'modo2') else 'real',
            n) for n in names] + [('real', 'en')],
              [('uint', 'u', 5), ('real', 'f', 12)],
              global_variables='uint s;int n;', init_fnc='s = 0; n = 0;',
              output_fnc='u[0] = (en > 0.5) ? 0x48594744 : 0; u[1] = s; u[2] = flags; u[3] = modo1; u[4] = modo2;'
                         'f[0]=p1; f[1]=p2; f[2]=q1; f[3]=q2; f[4]=id1; f[5]=id2; f[6]=iq1; f[7]=iq2; f[8]=vdc_ref; f[9]=eta; f[10]=vd_ref; f[11]=vq_ref;',
              update_fnc='n++; if (n >= 10) { n = 0; s++; }', execution_rate='inherit')
    for n in names:
        wire(T(S[n], 'out'), T(pk, n))
    wire(T(S['eth_en'], 'out'), T(pk, 'en'))
    se = comp('ETH VE Send', 'UDP orden', x0 + 1500, y0 + 400, dest_ip='192.168.0.20', destination_port='5001',
            sample_time='0.01',
              specify_local_port='True', local_send_port='5010', number_of_inputs='2',
              configuration='[' + u % ('u', 'uint', 5) + ', ' + u % ('f', 'real', 12) + ']')
    wire(T(pk, 'u'), T(se, 'u'))
    wire(T(pk, 'f'), T(se, 'f'))
    v = "{'signal_name': '%s', 'signal_type': 'variable', 'data_type': '%s', 'length': '4', 'endianess': 'little_endian', 'dimension': '%d'}"
    r = comp('ETH VE Receive', 'UDP estado', x0 + 1500, y0 + 900, local_receive_port='5002',
            execution_rate=TS_COM,
             configuration='[' + v % ('u', 'uint', 14) + ', ' + v % ('f', 'real', 20) + ']')
    un = ['magic', 'count', 'latido', 'seq', 'src', 'st1', 'st2', 'f1', 'f2', 'nr1', 'nr2', 'm1', 'm2', 'din']
    fn = ['P1', 'P2', 'Q1', 'Q2', 'frec1', 'frec2', 'V1a', 'V1b', 'V1c', 'V2a', 'V2b', 'V2c', 'I1a', 'I1b',
            'I1c', 'I2a', 'I2b', 'I2c', 'Vdc', 'Idc']
    for j, (t, L) in enumerate((('u', un), ('f', fn))):
        b = comp('Bus Split', 'sep ' + t, x0 + 1700, y0 + 700 + 700 * j, outputs=str(len(L)))
        wire(T(r, t), T(b, 'in'))
        for k, n in enumerate(L):
            p = comp('Probe', 'eth_' + n, x0 + 1850, y0 + 450 + 700 * j + 32 * k)
            wire(T(b, 'out' if k == 0 else 'out%d' % k), T(p, 'in'))

def start(conf, step='auto'):
    m.create_new_model()
    for k, v in (('hil_device', 'HIL101'), ('hil_configuration_id', CONF[conf]),
            ('simulation_time_step', step)):
        m.set_model_property_value(k, v)

def finish(name):
    """Guarda, compila y cierra el modelo"""
    f = os.path.abspath(os.path.join(OUT, name + '.tse'))
    m.save_as(f)
    ok = m.compile()
    print(name, 'compila:', ok, m.get_compiled_model_file(f) if ok else '')
    m.close_model()
    return ok

def build_io(name, pairs, cross='Dead time', can='CAN1', eth_port=2):
    """pairs = [(nombre, DI 1, DI 2)]: una pareja por analizador de PWM (hay 4)."""
    start('Pro 1', '1e-6')
    comms(can, eth_port)
    # Red y bus ficticios para las salidas analogicas (sin planta)
    y = 1600
    top, bot = [], []
    for i, (n, pr) in enumerate((('sa', dict(init_source_nature='Sine', init_rms_value='230',
            init_frequency='50', init_phase='0')),
                                 ('sb', dict(init_source_nature='Sine', init_rms_value='230',
                                         init_frequency='50', init_phase='240')),
                                 ('sc', dict(init_source_nature='Sine', init_rms_value='230',
                                         init_frequency='50', init_phase='120')),
                                 ('cte', dict(init_source_nature='Constant', init_const_value='750')))):
        s = comp('Voltage Source', 'F_' + n, 300 * i, y, rot='right', **pr)
        r = comp('Resistor', 'R_' + n, 300 * i + 100, y, rot='right', resistance='1000')
        v = comp('Voltage Measurement', n, 300 * i + 180, y, rot='right')
        net('a' + n, [T(s, 'p_node'), T(r, 'p_node'), T(v, 'p_node')], 300 * i, y - 90)
        bot += [T(s, 'n_node'), T(r, 'n_node'), T(v, 'n_node')]
    net('ref', bot + [T(comp('Ground', 'gnd', 0, y + 200), 'node')], 300, y + 90)
    out = ['freq', 'duty_cycle', 'status'] + (['min_dead_time',
            'max_dead_time'] if cross == 'Dead time' else ['phase_shift']) + ['min_pulse', 'max_pulse']
    for i, (n, d1, d2) in enumerate(pairs):
        a = comp('PWM Analyzer', 'Analizador ' + n, 1500, y + 260 * i, input1=str(d1), sec_ch_en='True',
                input2=str(d2),
                 cross_ch_analysis=cross, min_max_en='True', execution_rate='1e-3')
        for k, t in enumerate(out):
            p = comp('Probe', '%s_%s' % (n, t), 1700, y + 260 * i + 32 * k - 96)
            wire(T(a, t), T(p, 'in'))
    return finish(name)

def build_plant(name, red, tres=1, can='CAN1', eth_port=2):
    """red = True: cada convertidor contra su red; False: cada uno en isla con su carga.
    tres = convertidor SIN rama de neutro (3 hilos): el condensador de continua va en su
    nucleo y con las cuatro ramas no cabria. El otro convertidor tiene las cuatro.
    Sin contactores: con ellos la matriz de estados no cabe en la memoria del nucleo."""
    start('Pro 3', '1e-6')
    m.set_model_init_code("""
L_t = 1.25e-3      # inductancia lado convertidor
R_t = 0.0393
L_s = 1.25e-3      # inductancia lado red
R_s = 0.0393
C_f = 4e-6
R_d = 10.0
L_n = 3e-3         # inductancia de neutro
R_n = 0.0942
R_g = 0.1          # red
L_g = 9.7e-4
R_carga = 15.0     # carga por fase (en isla)
C_dc = 2200e-6     # condensador de continua de cada convertidor
R_esr = 0.01       # su resistencia serie
""")
    comms(can, eth_port, 0, -1600)
    F = 'abc'
    dcp, dcn = [], []
    for c in (1, 2):
        y0 = 1400 * (c - 1)
        legs = ((1, 2, 3, 4) if c == 1 else (5, 6, 7, 8))[:3 if c == tres else 4]
        B = [comp('Half Bridge', 'S%d%s' % (c, 'abcn'[k]), 200, y0 + 220 * k,
                ctrl_src='Digital input per switch', S_top=str(DI_LEG[l][0]), S_bot=str(DI_LEG[l][1])) for k,
                l in enumerate(legs)]
        lt, rt, cf, rd, ls, rs, lg, rg, rl = ([] for _ in range(9))
        iph, vph = [], []
        for k in range(3):
            y = y0 + 220 * k
            lt.append(comp('Inductor', 'Lt%d%s' % (c, F[k]), 340, y, inductance='L_t'))
            rt.append(comp('Resistor', 'Rt%d%s' % (c, F[k]), 420, y, resistance='R_t'))
            cf.append(comp('Capacitor', 'Cf%d%s' % (c, F[k]), 500, y + 60, rot='right', capacitance='C_f'))
            rd.append(comp('Resistor', 'Rd%d%s' % (c, F[k]), 500, y + 130, rot='right', resistance='R_d'))
            iph.append(comp('Current Measurement', 'I%d%s' % (c, F[k]), 580, y))
            ls.append(comp('Inductor', 'Ls%d%s' % (c, F[k]), 660, y, inductance='L_s'))
            rs.append(comp('Resistor', 'Rs%d%s' % (c, F[k]), 740, y, resistance='R_s'))
            vph.append(comp('Voltage Measurement', 'V%d%s' % (c, F[k]), 820, y + 80, rot='right'))
            if not red:
                rl.append(comp('Resistor', 'Rcarga%d%s' % (c, F[k]), 1050, y + 80, rot='right',
                        resistance='R_carga'))
                continue
            lg.append(comp('Inductor', 'Lg%d%s' % (c, F[k]), 1300, y, inductance='L_g'))
            rg.append(comp('Resistor', 'Rg%d%s' % (c, F[k]), 1380, y, resistance='R_g'))
        if c != tres:
            ln = comp('Inductor', 'Ln%d' % c, 340, y0 + 660, inductance='L_n')
            rn = comp('Resistor', 'Rn%d' % c, 420, y0 + 660, resistance='R_n')
        inn = comp('Current Measurement', 'I%dn' % c, 1100, y0 + 660)
        if red:
            vg = comp('Three Phase Voltage Source', 'Vred%d' % c, 1500, y0 + 220, init_rms_value='230',
                    init_frequency='50')
        # Solo una tierra: con dos, los nucleos quedarian unidos por ella
        gn = [T(comp('Ground', 'gnd', 1500, y0 + 760), 'node')] if c == 1 else []
        for k in range(3):
            y = y0 + 220 * k
            ph = F[k]
            wire(T(B[k], 'a_in'), T(lt[k], 'p_node'))
            wire(T(lt[k], 'n_node'), T(rt[k], 'p_node'))
            net('cap%d%s' % (c, ph), [T(rt[k], 'n_node'), T(cf[k], 'p_node'), T(iph[k], 'p_node')], 500, y)
            wire(T(cf[k], 'n_node'), T(rd[k], 'p_node'))
            wire(T(iph[k], 'n_node'), T(ls[k], 'p_node'))
            wire(T(ls[k], 'n_node'), T(rs[k], 'p_node'))
            net('pcc%d%s' % (c, ph), [T(rs[k], 'n_node'), T(vph[k], 'p_node'),
                    T((lg if red else rl)[k], 'p_node')], 820, y)
            if not red:
                continue
            wire(T(lg[k], 'n_node'), T(rg[k], 'p_node'))
            wire(T(rg[k], 'n_node'), T(vg, ph + '_node'))
        if c != tres:
            wire(T(B[3], 'a_in'), T(ln, 'p_node'))
            wire(T(ln, 'n_node'), T(rn, 'p_node'))
        net('n%d' % c, ([T(rn, 'n_node')] if c != tres else []) + [T(inn, 'p_node')] + [T(r,
                'n_node') for r in rd] + [T(v, 'n_node') for v in vph] , 820, y0 + 660)
        ext = [T(vg, 'n_node')] if red else [T(r, 'n_node') for r in rl]
        net('g%d' % c, [T(inn, 'n_node')] + ext + gn, 1400, y0 + 660)
        dcp.append([T(b, 'pos_out') for b in B])
        dcn.append([T(b, 'neg_out') for b in B])
    # Bus de continua: C + resistencia serie en el nucleo del convertidor de 3 hilos y, para
    # el otro, el propio acoplamiento TLM (no gasta estados ni mete retardo artificial). La
    # rama C-R es imprescindible: el TLM no tiene perdidas y sin ella la tension de bus oscila
    # a la mitad de la frecuencia de simulacion. La fuente y la medida van con el de 4 hilos.
    a, b = (0, 1) if tres == 1 else (1, 0)
    ya, yb = 1400 * a, 1400 * b
    c1 = comp('Capacitor', 'Cdc1', -360, ya + 240, rot='right', capacitance='C_dc')
    r1 = comp('Resistor', 'Resr1', -360, ya + 380, rot='right', resistance='R_esr')
    wire(T(c1, 'n_node'), T(r1, 'p_node'))
    cc = comp('Single Phase TLM Core Coupling', 'Cdc', -260, 1100, rot='right', type='Capacitive',
            capacitance='C_dc')
    vm = comp('Voltage Measurement', 'Vdc', -160, yb + 240, rot='right', sig_output='True',
            execution_rate='1e-4')
    src = comp('Signal Controlled Current Source', 'Idc_fuente', -260, yb + 240, rot='right')
    net('dcpA', dcp[a] + [T(c1, 'p_node'), T(cc, 'a_in')], 0, ya + 60)
    net('dcnA', dcn[a] + [T(r1, 'n_node'), T(cc, 'b_in')], 0, ya + 560)
    net('dcpB', dcp[b] + [T(cc, 'a_out'), T(vm, 'p_node'), T(src, 'p_node')], 60, yb + 60)
    net('dcnB', dcn[b] + [T(cc, 'b_out'), T(vm, 'n_node'), T(src, 'n_node')], 60, yb + 560)
    # Fuente de continua: tension con resistencia serie de 1 ohm y limite de 60 A
    vs = comp('SCADA Input', 'Vdc_fuente', -700, 250, execution_rate='1e-4', def_value='0')
    en = comp('SCADA Input', 'Vdc_on', -700, 330, execution_rate='1e-4', def_value='0')
    cf = cfun('fuente DC', -540, 300, [('real', 'v'), ('real', 'on'), ('real', 'vdc')], [('real', 'i', 1)],
              output_fnc='i = (on > 0.5) ? (v - vdc) / 1.0 : 0.0; if (i > 60.0) i = 60.0; if (i < -60.0) i = -60.0;', execution_rate='inherit')
    wire(T(vs, 'out'), T(cf, 'v'))
    wire(T(en, 'out'), T(cf, 'on'))
    wire(T(vm, 'out'), T(cf, 'vdc'))
    wire(T(cf, 'i'), T(src, 'in'))
    pi = comp('Probe', 'Ifuente', -400, 200)
    wire(T(cf, 'i'), T(pi, 'in'))
    return finish(name)

if __name__ == '__main__':
    todo = sys.argv[1:] or ['io_a', 'io_b', 'io_c', 'planta_red_1', 'planta_red_2', 'planta_isla_1',
            'planta_isla_2']
    if 'io_a' in todo:
        build_io('io_a', [('r%d' % k,) + DI_LEG[k] for k in (1, 2, 3, 4)])
    if 'io_b' in todo:
        build_io('io_b', [('r%d' % k,) + DI_LEG[k] for k in (5, 6, 7, 8)])
    if 'io_c' in todo:
        build_io('io_c', [('f12', 1, 2), ('f15', 1, 5), ('f18', 1, 13), ('fsync', 1, 17)], cross='Phase shift')
    # planta_<red|isla>_<k>: el convertidor k tiene las cuatro ramas y el otro, tres
    for red in ('red', 'isla'):
        for k in (1, 2):
            n = 'planta_%s_%d' % (red, k)
            if n in todo:
                build_plant(n, red == 'red', tres=3 - k)
