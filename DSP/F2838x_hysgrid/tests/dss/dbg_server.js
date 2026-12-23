// dbg_server.js - Servidor de depuracion por TCP (127.0.0.1:PUERTO) para los ensayos.
// Protocolo: una orden por linea, una respuesta por linea ("OK ..." o "ERR ...").
//   open <core>            abre sesion y conecta sin GEL: no reinicia ni borra, pero deja el nucleo parado (usar run)
//   sym <core> <fichero>   carga simbolos
//   run|halt|reset <core>  close <core>   ishalted <core>
//   ev <core> <expr>       evalua (lee o escribe) una expresion C
//   mem <core> <addr> <bits> <n>       lee memoria (hex)
//   quit
importPackage(Packages.com.ti.debug.engine.scripting);
importPackage(Packages.com.ti.ccstudio.scripting.environment);
importPackage(Packages.java.lang); importPackage(Packages.java.net); importPackage(Packages.java.io);
var PORT = parseInt(arguments[0]);
var CCXML = "C:/ti/c2000/C2000Ware_6_00_01_00/device_support/f2838x/common/targetConfigs/TMS320F28388D.ccxml";
var env = ScriptingEnvironment.instance();
env.traceSetConsoleLevel(TraceLevel.WARNING); env.setScriptTimeout(20000);
var srv = env.getServer("DebugServer.1"); srv.setConfig(CCXML);
var NAME = { cpu1: ".*C28xx_CPU1", cpu2: ".*C28xx_CPU2", cm: ".*Cortex_M4_0" }, S = {};
var ss = new ServerSocket(PORT, 1, InetAddress.getByName("127.0.0.1")); print("listo " + PORT);
var k = ss.accept(), rd = new BufferedReader(new InputStreamReader(k.getInputStream())), wr = new PrintWriter(k.getOutputStream(), true);
function cmd(a) {
  var c = a[1], s = S[c], r = "";
  switch (String(a[0])) {
  case "open": s = srv.openSession(NAME[c]); S[c] = s;
    try { s.expression.evaluate("GEL_UnloadAllGels()"); } catch (e) { return "ERR no se pudo quitar el GEL " + e; }
    s.target.connect(); return "halted=" + s.target.isHalted();
  case "sym": s.symbol.load(a.slice(2).join(" ")); return "";
  case "run": s.target.runAsynch(); return "";
  case "halt": s.target.halt(); return "";
  case "reset": s.target.reset(); return "";
  case "ishalted": return "" + s.target.isHalted();
  case "close": s.target.disconnect(); s.terminate(); delete S[c]; return "";
  case "ev": return "" + s.expression.evaluateToString(a.slice(2).join(" "));
  case "mem": var w = s.memory.readData(c == "cm" ? Memory.Page.PROGRAM : Memory.Page.DATA, Long.decode(a[2]).longValue(), parseInt(a[3]), parseInt(a[4]));
    var sb = new StringBuilder(); for (var i = 0; i < w.length; i++) sb.append(Long.toHexString(w[i] & 0xFFFFFFFF)).append(" "); return "" + sb;
  }
  return "?";
}
for (;;) {
  var l = rd.readLine(); if (l == null) break; l = String(l); if (l == "quit") break;
  try { wr.println("OK " + cmd(l.split(" "))); } catch (e) { wr.println("ERR " + String(e).replace(/\s+/g, " ")); }
}
for (var c in S) { try { S[c].target.disconnect(); S[c].terminate(); } catch (e) {} }
ss.close(); srv.stop(); print("cerrado");
