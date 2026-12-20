import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;

// args: <hex start> <count of 16-bit words>; prints big-endian words, 8 per line
public class Words extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    long s = Long.parseLong(a[0], 16); int n = Integer.parseInt(a[1]);
    StringBuilder sb = new StringBuilder();
    for (int i = 0; i < n; i++) {
      if (i % 8 == 0) { if (sb.length() > 0) println(sb.toString()); sb = new StringBuilder(String.format("%08x:", s + 2L * i)); }
      sb.append(String.format(" %04x", currentProgram.getMemory().getShort(toAddr(s + 2L * i)) & 0xffff));
    }
    println(sb.toString());
  }
}
