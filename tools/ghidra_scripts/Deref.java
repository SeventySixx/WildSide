import ghidra.app.script.GhidraScript;
import ghidra.program.model.mem.Memory;

// args: <hex table base> <hex byte index> <n words>; reads the long at base+index and dumps n big-endian words there.
public class Deref extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    long base = Long.parseLong(a[0], 16), idx = Long.parseLong(a[1], 16);
    int n = Integer.parseInt(a[2]);
    Memory m = currentProgram.getMemory();
    long ptr = m.getInt(toAddr(base + idx)) & 0xffffffffL;
    println(String.format("PTR [%x+%x] = %08x", base, idx, ptr));
    StringBuilder sb = new StringBuilder();
    for (int i = 0; i < n; i++) {
      if (i % 8 == 0) { if (sb.length() > 0) println(sb.toString()); sb = new StringBuilder(String.format("%08x:", ptr + 2L * i)); }
      sb.append(String.format(" %04x", m.getShort(toAddr(ptr + 2L * i)) & 0xffff));
    }
    println(sb.toString());
  }
}
