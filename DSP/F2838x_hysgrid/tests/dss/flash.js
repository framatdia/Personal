// flash.js - Graba los tres nucleos en flash y arranca desde flash.
// Uso: dss.bat flash.js <build/out> [check | cpu1+cpu2+cm]     check: solo mira si la flash esta vacia
importPackage(Packages.com.ti.debug.engine.scripting);
importPackage(Packages.com.ti.ccstudio.scripting.environment);
importPackage(Packages.java.lang);
var CCXML = "C:/ti/c2000/C2000Ware_6_00_01_00/device_support/f2838x/common/targetConfigs/TMS320F28388D.ccxml";
var OUT = arguments[0], check = (arguments.length > 1 && arguments[1] == "check");
var ONLY = (arguments.length > 1 && !check) ? String(arguments[1]).split("+") : ["cpu1", "cpu2", "cm"];
var env = ScriptingEnvironment.instance();
env.traceSetConsoleLevel(TraceLevel.WARNING);
env.setScriptTimeout(180000);
var srv = env.getServer("DebugServer.1"); srv.setConfig(CCXML);
var c1 = srv.openSession(".*C28xx_CPU1"), c2 = srv.openSession(".*C28xx_CPU2"), cm = srv.openSession(".*Cortex_M4_0");
function t(m) { print("[" + ((System.currentTimeMillis() - T0) / 1000).toFixed(1) + " s] " + m); }
var T0 = System.currentTimeMillis();
function blank(s, page, addr, size, n) {
  var w = s.memory.readData(page, addr, size, n), used = 0;
  for (var i = 0; i < n; i++) if ((w[i] & 0xFFFF) != 0xFFFF) used++;
  return used;
}
try {
  c1.target.connect(); t("CPU1 conectado");
  c2.target.connect(); t("CPU2 conectado");
  cm.target.connect(); t("CM conectado");
  if (check) {
  var a28 = [0x80000,0x82000,0x84000,0x88000,0x90000,0xA0000,0xB8000], am = [0x200000,0x204000,0x210000,0x240000,0x270000];
  for (var i = 0; i < a28.length; i++) t("flash 0x" + Long.toHexString(a28[i]) + " palabras no vacias (de 64): CPU1 " + blank(c1, Memory.Page.PROGRAM, a28[i], 16, 64) + "  CPU2 " + blank(c2, Memory.Page.PROGRAM, a28[i], 16, 64));
  for (var i = 0; i < am.length; i++) t("flash CM 0x" + Long.toHexString(am[i]) + " no vacias (de 64): " + blank(cm, Memory.Page.PROGRAM, am[i], 32, 64));
  }
  if (!check) {
    var S = [[c1, "cpu1"], [c2, "cpu2"], [cm, "cm"]];
    for (var i = 0; i < 3; i++) {
      if (ONLY.indexOf(S[i][1]) < 0) continue;
      S[i][0].flash.options.setString("FlashEraseSelection", "Necessary Sectors Only (for Program Load)");
      S[i][0].memory.loadProgram(OUT + "/" + S[i][1] + "/" + S[i][1] + ".out");
      t(S[i][1] + " grabado y verificado");
    }
  }
} catch (e) { print("ERROR: " + e); }
c1.terminate(); c2.terminate(); cm.terminate(); srv.stop(); t("fin");
