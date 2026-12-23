"""Servidor propio de Typhoon (sin interfaz) para los ensayos.

El cliente de Typhoon se conecta al primer Control Center que encuentra, que
puede ser el que tenga abierto el usuario. Aqui se lanza uno aparte con -hapi y
se fijan a el los puertos de las API, buscandolo por el PID de quien escucha.
"""
import os, sys, json, subprocess, time
EXE = os.path.join(os.path.dirname(os.path.dirname(sys.executable)), 'typhoon_hil.exe')
PIDF = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'results', 'thcc.json')

def _listen(pid):
    out = subprocess.run(['netstat', '-ano', '-p', 'TCP'], capture_output=True, text=True).stdout
    return [int(l.split()[1].rsplit(':', 1)[1]) for l in out.splitlines() if l.split()[-1:] == [str(pid)]
            and 'LISTEN' in l.upper() + ' LISTEN']

def _ports(pid, timeout=90):
    import zmq
    t0 = time.time()
    while time.time() - t0 < timeout:
        for p in _listen(pid):
            if 50000 <= p <= 50100:
                s = zmq.Context.instance().socket(zmq.SUB)
                s.setsockopt(zmq.LINGER, 0)
                s.setsockopt_string(zmq.SUBSCRIBE, '')
                s.connect('tcp://localhost:%d' % p)
                if s.poll(4000):
                    r = s.recv_json().get('result')
                    s.close()
                    return r[2]
                s.close()
        time.sleep(1)
    raise RuntimeError('el servidor propio de Typhoon no se anuncia')

def start():
    """Lanza (o reutiliza) el servidor propio y devuelve sus puertos."""
    if os.path.exists(PIDF):
        d = json.load(open(PIDF))
        if _listen(d['pid']):
            return d
    p = subprocess.Popen([EXE, '-hapi'], creationflags=0x00000008 | 0x00000200, stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True)
    d = {'pid': p.pid, 'ports': _ports(p.pid)}
    json.dump(d, open(PIDF, 'w'))
    return d

def stop():
    if os.path.exists(PIDF):
        d = json.load(open(PIDF))
        subprocess.run(['taskkill', '/PID', str(d['pid']), '/T', '/F'], capture_output=True)
        os.remove(PIDF)

def use():
    """Dirige las API de este proceso al servidor propio."""
    import typhoon.api.common as c
    d = start()
    c.get_server_configuration = lambda t: ('localhost', d['ports'][t]['server_rep_port'])
    c.ConnectionMixin._ping = lambda self, *a, **k: True
    return d

if __name__ == '__main__':
    if sys.argv[1:] == ['stop']:
        stop()
        print('parado')
    else:
        print(json.dumps(start(), indent=1)[:1500])
