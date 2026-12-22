"""Cambia la configuracion del HIL101 (1 = Pro 1: io_a/b/c; 3 = Pro 3: plantas).
   thpy hil_config.py <id>     No fuerza ni actualiza la version de firmware."""
import sys, time
import thcc; thcc.use()
from typhoon.api.device_manager import device_manager as dm
def info():
    for x in dm.get_available_devices() or []:
        if x['product_name'] == 'HIL101': return x
def wait(t=150):
    t0 = time.time()
    while time.time() - t0 < t:
        x = info()
        if x: return x
        time.sleep(4)
    raise RuntimeError('HIL101 no detectado')
def ensure(cfg):
    x = wait()
    if x['configuration'] == cfg: return x
    fw = x['fw_release']; print('HIL101: configuracion %s -> %s' % (x['configuration'], cfg), flush=True)
    r = dm.update_firmware(x['serial_number'], configuration_id=cfg); print('  resultado', r, flush=True); time.sleep(8); x = wait()
    if x['configuration'] != cfg: raise RuntimeError('configuracion %s' % x)
    print('  ahora', x['configuration'], 'firmware', x['fw_release'], '(antes %s)' % fw, flush=True); return x
if __name__ == '__main__':
    print({k: v for k, v in (ensure(int(sys.argv[1])) if len(sys.argv) > 1 else wait()).items() if k in ('configuration', 'fw_release', 'interface', 'busy')})
