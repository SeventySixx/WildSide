import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.Function;
import ghidra.program.model.mem.Memory;

public class Entry extends GhidraScript {
  private long u32(Memory m, long a) throws Exception { return m.getInt(toAddr(a)) & 0xffffffffL; }

  private void dis(Address a, int max) throws Exception {
    Instruction i = getInstructionAt(a);
    for (int n = 0; n < max && i != null; n++) {
      println(String.format("  %s  %s", i.getAddress(), i));
      String mn = i.getMnemonicString();
      if (mn.startsWith("rts") || mn.startsWith("rte") || mn.startsWith("jmp") || mn.startsWith("bra")) break;
      i = i.getNext();
    }
  }

  public void run() throws Exception {
    Memory m = currentProgram.getMemory();
    println("SP_INIT " + String.format("%08x", u32(m, 0)));
    println("VECTORS (index addr -> target)");
    for (int v = 0; v < 64; v++) {
      long t = u32(m, v * 4L);
      Function f = getFunctionAt(toAddr(t));
      println(String.format("V%02d %03x -> %08x %s", v, v * 4, t, f == null ? "" : f.getName()));
    }
    println("HEADER 0x100..0x1ff:");
    byte[] h = new byte[0x100];
    m.getBytes(toAddr(0x100), h);
    println(new String(h, "US-ASCII").replaceAll("[^\\x20-\\x7e]", "."));
    long[] eps = { u32(m, 4), u32(m, 0x70), u32(m, 0x78) };
    String[] names = { "RESET", "HBLANK(lvl4)", "VBLANK(lvl6)" };
    for (int k = 0; k < 3; k++) {
      println("== " + names[k] + " @ " + String.format("%08x", eps[k]));
      dis(toAddr(eps[k]), 80);
    }
  }
}
