"""Figuras y tablas del informe a partir de tests/results (python figuras.py)."""
import json, os, re
import numpy as np, matplotlib
matplotlib.use('Agg'); import matplotlib.pyplot as plt
A = os.path.dirname(os.path.abspath(__file__)); RES = os.path.join(A, '..', 'results')
J = lambda n: json.load(open(os.path.join(RES, n + '.json')))
def N(n):
    z = np.load(os.path.join(RES, n + '.npz')); return z['t'], {k: z[k] for k in z.files if k != 't'}
C = {1: '#257de0', 2: '#f47230'}; F = dict(a='#257de0', b='#f47230', c='#00b894'); INK, MUT, REF = '#191919', '#666666', '#9a9a9a'
plt.rcParams.update({'font.size': 8, 'font.family': 'serif', 'mathtext.fontset': 'cm', 'axes.spines.top': False, 'axes.spines.right': False, 'axes.edgecolor': '#b0b0b0', 'axes.labelcolor': INK, 'xtick.color': MUT, 'ytick.color': MUT,
    'axes.grid': True, 'grid.color': '#e6e6e6', 'grid.linewidth': 0.5, 'lines.linewidth': 1.2, 'legend.frameon': False, 'axes.titlesize': 8, 'axes.titlelocation': 'left', 'figure.constrained_layout.use': True})
def out(f, n): f.savefig(os.path.join(A, 'fig', n + '.pdf')); f.savefig(os.path.join(A, 'fig', n + '.png'), dpi=110); plt.close(f)
def legend(f, h, **k): f.legend(handles=h, loc='outside upper center', ncol=len(h), **k)
ln = lambda c, l, **k: plt.Line2D([], [], color=c, label=l, **k)
CONV = [ln(C[1], 'Convertidor 1 (CPU1)'), ln(C[2], 'Convertidor 2 (CPU2)'), ln(REF, 'Consigna', ls='--')]
def ma(x, n): return np.convolve(np.pad(x, (n // 2, n - 1 - n // 2), 'edge'), np.ones(n) / n, 'valid')
NOM = {'1': 'OPEN\\_LOOP', '2': 'CC\\_DQ', '3': 'CC\\_PQ', '4': 'PI\\_VSG\\_CC', '8': 'CC\\_AB', '10': 'VC\\_DQ', '11': 'STATCOM', '12': 'S\\_OL', '13': 'S\\_VC', '14': 'S\\_CC', '15': 'PI\\_VSG\\_VC', '16': 'PI\\_VSG\\_OL'}
PQ = [3, 8, 4, 15, 16, 12, 13, 14]; plain = lambda m: NOM[str(m)].replace('\\_', '_')

# --- Respuesta en P y Q de los controladores contra red
for var, un, lab in (('p', 'kW', 'P'), ('q', 'kvar', 'Q')):
    f, ax = plt.subplots(4, 2, figsize=(6.3, 4.6))
    for m, a in zip(PQ, ax.flat):
        ref = {'p': (0.4 if m in (3, 8) else 0.3), 'q': (0.2 if m in (3, 8) else 0.1)}[var] * 20
        for c in (1, 2): t, x = N('t05_c%d_m%02d_%s' % (c, m, var)); a.plot(t, x[var] / 1e3, color=C[c], lw=1.1, alpha=0.9)
        a.axhline(ref, color=REF, ls='--', lw=0.9, zorder=0); a.set_title('%s (modo %d)' % (plain(m), m)); a.set_ylabel('%s (%s)' % (lab, un)); a.set_xlim(0, t[-1])
    for a in ax[-1]: a.set_xlabel('t (s)')
    legend(f, CONV); out(f, 'ctrl_' + var)

# --- Lazo dq y STATCOM
f, ax = plt.subplots(2, 2, figsize=(6.3, 3.7))
for a, (m, v, ref, tt, un) in zip(ax.flat, ((2, 'iq', -15, 'CC_DQ: escalón de $i_q$', 'A'), (2, 'id', 10, 'CC_DQ: escalón de $i_d$', 'A'), (11, 'vdc', 755, 'STATCOM: escalón de $V_{dc}$', 'V'), (11, 'id', 10, 'STATCOM: escalón de $i_d$', 'A'))):
    for c in (1, 2): t, x = N('t05_c%d_m%02d_%s' % (c, m, v)); a.plot(t * 1e3, x[v], color=C[c], lw=0.9)
    a.axhline(ref, color=REF, ls='--', lw=0.9, zorder=0); a.set_title(tt); a.set_ylabel(un); a.set_xlim(0, t[-1] * 1e3); a.set_xlabel('t (ms)')
legend(f, CONV); out(f, 'ctrl_dq')

# --- Formas de onda
f, ax = plt.subplots(2, 2, figsize=(6.3, 3.5), sharex=True, sharey='row')
for c in (1, 2):
    t, x = N('t05_c%d_m03_onda' % c); k = t < t[0] + 0.045; tt = (t[k] - t[0]) * 1e3
    for p in 'abc': ax[0, c - 1].plot(tt, x['V%d%s' % (c, p)][k], color=F[p], lw=0.8); ax[1, c - 1].plot(tt, x['I%d%s' % (c, p)][k], color=F[p], lw=0.8)
    ax[0, c - 1].set_title('Convertidor %d' % c); ax[1, c - 1].set_xlabel('t (ms)')
ax[0, 0].set_ylabel('Tensión en el PCC (V)'); ax[1, 0].set_ylabel('Corriente de red (A)'); legend(f, [ln(F[p], 'Fase ' + p) for p in 'abc']); out(f, 'ondas')

# --- Isla
f, ax = plt.subplots(2, 2, figsize=(6.3, 3.6))
for c in (1, 2):
    t, x = N('t06_c%d_m15_arr' % c); ax[0, 0].plot(t, np.hypot(x['vd'], x['vq']), color=C[c]); ax[1, 0].plot(t, x['omega'] / 2 / np.pi, color=C[c])
    t, x = N('t06_c%d_m10_esc' % c); ax[0, 1].plot(t * 1e3, -x['vq'], color=C[c], lw=0.9)
    t, x = N('t06_c%d_m01_esc' % c); ax[1, 1].plot(t * 1e3, np.hypot(x['vd'], x['vq']), color=C[c], lw=0.9)
ax[0, 0].set_title('PI_VSG_VC: arranque en negro'); ax[0, 0].set_ylabel('$|v|$ (V pico)'); ax[1, 0].set_ylabel('f (Hz)'); ax[1, 0].set_xlabel('t (s)'); ax[1, 0].set_title('PI_VSG_VC: frecuencia con P-f')
ax[0, 1].axhline(100, color=REF, ls='--', lw=0.9); ax[0, 1].set_title('VC_DQ: escalón de $v_q$ de 60 a 100 V'); ax[0, 1].set_ylabel('$-v_q$ (V)'); ax[1, 1].set_title('OPEN_LOOP: índice de 0.5 a 0.8'); ax[1, 1].set_ylabel('$|v|$ (V pico)'); ax[1, 1].set_xlabel('t (ms)')
legend(f, CONV); out(f, 'isla')

# --- Arranque en isla
f, ax = plt.subplots(2, 2, figsize=(6.3, 3.3), sharex='col', sharey='row')
for k, (e, tt) in enumerate((('m15', 'Con la rampa del firmware'), ('directo_m15', 'Directo a tensión nominal'))):
    for c in (1, 2):
        t, x = N('t12_c%d_%s' % (c, e)); n = max(1, int(0.02 / (t[1] - t[0])))
        for j, s in enumerate('VI'): ax[j, k].plot(t - t[0], np.sqrt(ma(sum(x['%s%d%s' % (s, c, q)] ** 2 for q in 'abc') / 3, n)), color=C[c])
    ax[0, k].axhline(230.94, color=REF, ls='--', lw=0.9); ax[0, k].set_title(tt); ax[1, k].set_xlabel('t (s)')
ax[0, 0].set_ylabel('V (V rms)'); ax[1, 0].set_ylabel('I (A rms)'); legend(f, CONV[:2] + [ln(REF, 'Nominal', ls='--')]); out(f, 'arr_isla')

# --- Perturbaciones de red y cuatro hilos
f, ax = plt.subplots(2, 2, figsize=(6.3, 3.7))
for c in (1, 2):
    t, x = N('t08_c%d_frec_m15_rampa' % c); ax[0, 0].plot(t, x['p'] / 1e3, color=C[c]); ax[0, 1].plot(t, x['omega'] / 2 / np.pi, color=C[c])
    t, x = N('t08_c%d_hueco200' % c); ax[1, 0].plot(t * 1e3, np.hypot(x['id'], x['iq']), color=C[c], lw=0.9)
ax[0, 0].set_title('PI_VSG_VC: red de 50 a 49.5 Hz en 0.5 s'); ax[0, 0].set_ylabel('P (kW)'); ax[0, 1].set_title('PI_VSG_VC: frecuencia'); ax[0, 1].set_ylabel('f (Hz)'); ax[0, 0].set_xlabel('t (s)'); ax[0, 1].set_xlabel('t (s)')
ax[1, 0].set_title('CC_PQ: hueco de red a 200 V'); ax[1, 0].set_ylabel('$|i|$ (A pico)'); ax[1, 0].set_xlabel('t (ms)')
a = ax[1, 1]
for e, st, l in (('4h_k0', C[1], 'Sin resonante 3'), ('4h_k640', '#00b894', 'Con resonante 3')):
    t, x = N('t08_c1_' + e); k = t < t[0] + 0.04; a.plot((t[k] - t[0]) * 1e3, ma(x['I1n'], 25)[k], color=st, lw=1.0, label=l)
a.set_title('CC_AB a 4 hilos: corriente de neutro'); a.set_ylabel('$i_n$ (A)'); a.set_xlabel('t (ms)'); a.legend(loc='upper right', fontsize=6.5); a.set_ylim(-1.5, 2.2)
legend(f, CONV[:2]); out(f, 'perturb')

# --- Back-to-back
f, ax = plt.subplots(2, 4, figsize=(6.5, 3.3), sharex=True, sharey='row')
for k, (s, tt) in enumerate((('A', '1: STATCOM\n2: CC_PQ'), ('B', '1: STATCOM\n2: PI_VSG_VC'), ('C', '1: CC_PQ\n2: STATCOM'), ('D', '1: PI_VSG_VC\n2: STATCOM'))):
    t, x = N('t09_%s_P-0.4' % s); t = t - t[0]
    for c in (1, 2):
        p = sum(x['V%d%s' % (c, q)] * x['I%d%s' % (c, q)] for q in 'abc'); ax[0, k].plot(t, ma(p, 63) / 1e3, color=C[c], lw=1.0)
    ax[1, k].plot(t, x['Vdc'], color='#6a4ce2', lw=1.0); ax[1, k].axhline(730, color=REF, ls='--', lw=0.8); ax[0, k].set_title(tt); ax[1, k].set_xlabel('t (s)')
ax[0, 0].set_ylabel('P (kW)'); ax[1, 0].set_ylabel('$V_{dc}$ (V)'); legend(f, CONV); out(f, 'b2b')

# --- Disparo por hardware
f, ax = plt.subplots(2, 2, figsize=(6.3, 3.4), sharex='col', height_ratios=(2, 1.3))
for k, (ch, tt) in enumerate((('I2a', 'Comparador analógico (CMPSS), canal $i_{2a}$'), ('I2n', 'Comparación en el ADC (PPB), canal $i_{2n}$'))):
    t, x = N('t07_hw_' + ch); q = (t > -120) & (t < 120); ax[0, k].plot(t[q], np.abs(x['y'][q]), color=C[2]); ax[0, k].axhline(35, color=REF, ls='--', lw=0.9); ax[0, k].set_title(tt)
    for i, n in enumerate(('5A', '5B', '6A', '6B')): ax[1, k].plot(t[q], x['pwm'][i][q] * 0.7 + (3 - i), color=INK, lw=0.8)
    ax[1, k].set_yticks([3.35, 2.35, 1.35, 0.35], ['5A', '5B', '6A', '6B']); ax[1, k].set_xlabel('t desde el cruce de 35 A (µs)'); ax[1, k].grid(False)
ax[0, 0].set_ylabel('|Corriente| (A)'); ax[1, 0].set_ylabel('PWM'); out(f, 'disparo')

# =================== Tablas ===================
def tab(n, rows): open(os.path.join(A, 'tab', n + '.tex'), 'w', encoding='utf-8').write('\n'.join(' & '.join(re.sub(r'^-(?=\d)', r'$-$', str(z)) for z in r) + r' \\' for r in rows) + '\n')
def nm(x, d=0):
    if x is None: return '--'
    v = '%.*f' % (d, x); return v.lstrip('-') if float(v) == 0 else v
R5 = {c: J('t05_c%d_2_3_8_4_15_16_12_13_14_11' % c) for c in (1, 2)}
def rng(t, x, ref):                                   # ajuste al 5 % del escalon con media movil de 20 ms
    n = max(1, int(0.02 / (t[1] - t[0]))); y = ma(x, n); y0 = x[:20].mean(); s = ref - y0; i0 = np.argmax(np.abs(ma(x, max(3, n // 10)) - y0) > abs(0.05 * s)); w = np.where(np.abs(y - y[-len(y) // 10:].mean()) > abs(0.05 * s))[0]
    return y[-len(y) // 10:].mean(), 100 * max(0, ((y - y0) / s).max() - (y[-len(y) // 10:].mean() - y0) / s), 1e3 * (t[w[-1]] - t[i0])
rows = []
for m in PQ:
    for c in (1, 2):
        r = R5[c][str(m)]; e = []
        for v, ref in (('p', r['p']['ref']), ('q', r['q']['ref'])): t, x = N('t05_c%d_m%02d_%s' % (c, m, v)); e.append(rng(t, x[v], ref))
        g = r['carga']; rows.append(((r'\multirow{2}{*}{%s (%d)}' % (NOM[str(m)], m)) if c == 1 else '', c, nm(r['p']['ref']), nm(r['p']['final']), nm(g['P']), nm(e[0][1], 1), nm(e[0][2]), nm(r['q']['ref']), nm(r['q']['final']), nm(g['Q']), nm(max(z[1] for z in g['I']), 1)))
tab('ctrl_pq', rows)
rows = []
for m, v, ref, d, u in ((2, 'iq', -15, 2, 'A'), (2, 'id', 10, 2, 'A'), (11, 'vdc', 755, 1, 'V'), (11, 'id', 10, 2, 'A')):
    for c in (1, 2):
        t, x = N('t05_c%d_m%02d_%s' % (c, m, v)); r = R5[c][str(m)]; f_, o, ts = rng(t, x[v], ref); rows.append((NOM[str(m)] if c == 1 else '', '$%s$' % {'iq': 'i_q', 'id': 'i_d', 'vdc': 'V_{dc}'}[v] if c == 1 else '', c, '%g %s' % (ref, u), nm(r[v]['final'], d), nm(o, 1), nm(ts), nm(max(z[1] for z in r['carga']['I']), 1)))
tab('ctrl_dq', rows); rows = []
for m in (1, 10, 12, 13, 15, 16):
    for c in (1, 2):
        r = J('t06_isla_c%d' % c)[str(m)]; P = r['dsp']['p']; th = {1: 50, 10: 50}.get(m) or (50 - P / (100 * np.pi) / 12.15 / (2 * np.pi) if m in (12, 13) else 50 - P / 20000 / 20 * 50)
        rows.append((NOM[str(m)] + ' (%d)' % m if c == 1 else '', c, nm(r['f'], 3), nm(th, 3), nm(np.mean([z[0] for z in r['V']]), 1), nm(max(z[1] for z in r['V']), 2), nm(np.mean([z[0] for z in r['I']]), 2), nm(r['P'])))
tab('isla', rows)
RA = {c: {**J('t12_c%d_modos' % c), **J('t12_c%d_extra' % c), **J('t12_c%d_red' % c)} for c in (1, 2)}
rows = []
for m in (12, 13, 15, 16):
    for c in (1, 2):
        a, b, g = RA[c][str(m)], RA[c]['directo%d' % m], RA[c]['red%d' % m]
        res = lambda r: 'En marcha' if r['estado'][0] == 2 else 'Fallo %d' % r['estado'][1][0]
        rows.append((NOM[str(m)] + ' (%d)' % m if c == 1 else '', c, nm(a['t_5_95'], 2), nm(a['Vmax'], 1), nm(a['Ipk'], 1), res(a), nm(b['Vmax']), nm(b['Ipk'], 1), res(b), nm(g['Ipk'], 1), res(g)))
tab('arranque', rows)
R8 = {c: J('t08_c%d_pfr_pvc_frec_hueco_4h_svpwm' % c) for c in (1, 2)}
tab('pfr', [(nm(a[0], 2), nm(a[2]), nm(a[1]), nm(b[1])) for a, b in zip(R8[1]['pfr'], R8[2]['pfr'])])
tab('pvc', [(nm(a[0]), nm(a[1], 1), nm(a[2], 1), nm(a[4]), nm(a[3]), nm(b[2], 1), nm(b[4]), nm(b[3])) for a, b in zip(R8[1]['pvc'], R8[2]['pvc'])])
rows = []; R9 = J('t09_b2b')
for s in 'ABCD':
    for i, q in enumerate(R9[s]['pasos']):
        rows.append(((s if i == 0 else ''), '$%s \\rightarrow %g$ %s' % (re.sub(r'^(\D)(\D?)(\d)$', r'\1_{\2\3}', q['orden'][0]), q['orden'][1], 'A' if 'd' in q['orden'][0] else 'pu'), *[nm(z) for z in (*q['P1Q1'], *q['P2Q2'])], nm(q['Vdc'][0], 0) + '--' + nm(q['Vdc'][1], 0), nm(q['Vdc'][2], 1), nm(q['I1'][1], 1), nm(q['I2'][1], 1)))
tab('b2b', rows)
R7 = J('t07_prot'); rows = []
HWN = {'I1a': ('IM\\_1', 'CMPSS4'), 'I1b': ('IM\\_2', 'PPB'), 'I1c': ('IM\\_3', 'PPB'), 'I1n': ('IM\\_DC\\_2$^*$', 'PPB'), 'I2a': ('IM\\_5', 'CMPSS1'), 'I2b': ('IM\\_6', 'PPB'), 'I2c': ('IM\\_7', 'CMPSS2'), 'I2n': ('IM\\_8', 'PPB'), 'Vdc': ('IM\\_DC\\_1$^*$', 'CMPSS7')}
for n, (ch, me) in HWN.items():
    h, s = R7['hw'][n], R7['sw'][n]; i = 1 if n[1] == '2' else 0; ok = lambda r, cs: '%d/%d' % (sum(x[i] in cs for x in r['fallo']), len(r['fallo']))
    hu = nm(min(h['us'])) + ('--' + nm(max(h['us'])) if max(h['us']) > min(h['us']) else '')
    rows.append((('$i_{%s}$' % n[1:]) if n != 'Vdc' else '$V_{dc}$', ch, me, ok(h, (9,)), hu, ok(s, (1, 8, 9)), {(3, 2): '1', (2, 3): '2', (3, 3): '1 y 2'}[tuple(h['estado'][0])]))
tab('disparos', rows)
R2 = J('t02_io'); AOC = {7: 'IM\\_1', 8: 'IM\\_2', 1: 'IM\\_3', 3: 'IM\\_5', 4: 'IM\\_6', 5: 'IM\\_7', 6: 'IM\\_8', 9: 'MV\\_1', 10: 'MV\\_2', 11: 'MV\\_3', 12: 'MV\\_4', 13: 'MV\\_5', 14: 'MV\\_6', 15: 'IM\\_DC\\_1', 16: 'IM\\_DC\\_2'}
g = R2['adc']; tab('adc', [(k, AOC[k], nm(100 * (g['ajuste'][str(k)][0] - 1), 2), nm(1e3 * g['ajuste'][str(k)][1], 1), nm(1e3 * g['ajuste'][str(k)][2], 2), nm(1e3 * max(g['std'][str(k)]), 2)) for k in sorted(AOC)])
rows = []
for l in range(1, 9):
    p = R2['pwm']['io_a' if l < 5 else 'io_b']; e = p['eta0'] if l not in (4, 8) else p['eta0_4h']; q = lambda n, j: e['r%d_%s' % (l, n)][j]
    dt = [1e6 * z for z in (min(q('min_dead_time[0]', 0), q('min_dead_time[1]', 0)), max(q('max_dead_time[0]', 2), q('max_dead_time[1]', 2)))]; rows.append((l, 1 if l < 5 else 2, nm(q('freq[0]', 1), 1), nm(q('duty_cycle[0]', 1), 4), nm(q('duty_cycle[1]', 1), 4), nm(dt[0], 3) + '--' + nm(dt[1], 3)))
tab('pwm', rows)

# =================== Valores sueltos del texto ===================
M = {}; r1 = J('t01_dsp'); fin = r1['final']; a = r1['arranques']
M.update(nArr=len(a), okArr=sum(v['g_cpu2_boot_ok'] == 1 and v['g_cpu2_dead'] == 0 and v['g_ipc_c2_c1.seq_done'] > 1000 for v in a), fIsr=nm(r1['f_isr'], 2), fIsrPpm=nm((r1['f_isr'] / 2e4 - 1) * 1e6), fIsrInc=nm(r1['f_isr_inc_ppm']),
         isrA=fin['g_isr_cycles_max'], isrAus=nm(fin['g_isr_cycles_max'] / 200, 1), isrApc=nm(fin['g_isr_cycles_max'] / 100), isrB=fin['g_ipc_c2_c1.isr_cycles'], isrBus=nm(fin['g_ipc_c2_c1.isr_cycles'] / 200, 1), isrBpc=nm(fin['g_ipc_c2_c1.isr_cycles'] / 100))
c = R2['can']; e = R2['eth']; y = R2['sync']
M.update(canT=nm(c['t'], 1), canRx=nm(c['rx_dsp']), canTx=nm(c['rx_hil']['rx_ST_cnt']), canBusoff=nm(c['busoff']), canErr=nm(max(abs(p - q) for p, q in c['valores'].values()), 4), ethT=nm(e['t'], 1), ethRx=nm(e['rx_dsp']), ethTx=nm(e['tx_dsp_hil']), ethIgn=nm(e['prioridad_can']['ignoradas_2s']),
         syA=nm(y['g_sync_min[0]'] / 100, 2), syB=nm(y['g_sync_max[0]'] / 100, 2), syC=nm(y['g_sync_min[1]'] / 100, 2), syD=nm(y['g_sync_max[1]'] / 100, 2), syN=nm(y['g_sync_n[0]'] - y['n0'][0]), syM=nm(y['g_sync_n[1]'] - y['n0'][1]))
u = R2['adc']['ajuste'].values(); G = [100 * (z[0] - 1) for z in u]; M.update(adcGmin=nm(min(G), 2), adcGmax=nm(max(G), 2), adcOmin=nm(1e3 * min(z[1] for z in u), 1), adcOmax=nm(1e3 * max(z[1] for z in u), 1), adcInl=nm(1e3 * max(z[2] for z in u), 2), adcSd=nm(1e3 * max(max(z) for z in R2['adc']['std'].values()), 2))
q = R2['pwm']['io_c']['eta0']; M.update(desf=nm(abs((q['f15_phase_shift'][1] + 180) % 360 - 180), 3), desfNs=nm(abs((q['f15_phase_shift'][1] + 180) % 360 - 180) / 360 * 1e5))
z = R9['resistencia']; M.update(resT=nm(z['t']), resCan=nm(z['tramas']['rx_ST_cnt']), resEth=nm(z['tramas']['eth_count']), resOvf=nm(z['fin']['g_adc_ovf'] - z['ini']['g_adc_ovf']), resLate=nm(z['fin']['g_dma_late'] - z['ini']['g_dma_late']), resIsr=nm(z['fin']['g_isr_cycles_max']), resVa=nm(z['Vdc'][0], 1), resVb=nm(z['Vdc'][1], 1), resRun='siempre en RUN' if z['siempre_RUN'] else 'NO SIEMPRE EN RUN')
V = [p['Vdc'][:2] for s in 'ABCD' for p in R9[s]['pasos']]; M.update(bbVa=nm(min(v[0] for v in V)), bbVb=nm(max(v[1] for v in V)))
M.update(toRun=nm(R7['timeout']['t'], 2), cpuSt=R7['cpu2']['estado'][1], cpuF=R7['cpu2']['fallo'][1])
for c in (1, 2):
    w = 'AB'[c - 1]; r = R8[c]
    M['nTres' + w], M['nCuatro' + w], M['nRes' + w] = (nm(r[k]['In'], 3) for k in ('3h_k0', '4h_k0', '4h_k640'))
M.update(etaA=nm(R8[1]['mod0']['eta_max'], 3), etaB=nm(R8[1]['mod1']['eta_max'], 3))
vi = [np.mean([z[0] for z in J('t06_isla_c%d' % c)[str(m)]['V']]) for c in (1, 2) for m in (12, 13, 15, 16)]; ir = [RA[c]['red%d' % m]['Ipk'] for c in (1, 2) for m in (12, 13, 15, 16)]
M.update(islaVa=nm(min(vi)), islaVb=nm(max(vi)), redIa=nm(min(ir), 1), redIb=nm(max(ir), 1), pllA=nm(N('t05_c1_m03_q')[1]['omega'][-300:].std() / 2 / np.pi, 2), pllB=nm(N('t05_c2_m03_q')[1]['omega'][-300:].std() / 2 / np.pi, 2))
x = J('t11_pvc'); M.update(pvcOff=nm(x['c2_pvc0']['q']), pvcOn=nm(x['c2_pvc1']['q']), pvcVd=nm(np.mean([x['c2_pvc1']['vrms[%d]' % k] for k in range(3)]), 1), pvcVh=nm(np.mean(x['c2_pvc1']['hil_V']), 1))
M.update(isrMax=max(R5[c]['isr']['g_isr_cycles_max'] for c in (1, 2)))
open(os.path.join(A, 'tab', 'valores.tex'), 'w', encoding='utf-8').write(''.join('\\newcommand{\\v%s}{%s}\n' % (k[0].upper() + k[1:], str(v).replace('-', '\\ensuremath{-}')) for k, v in M.items()))
print(M)
