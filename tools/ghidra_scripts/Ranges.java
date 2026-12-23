import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;

// args: <hex end> ... <bytes before>: disassembles the given number of bytes before each address, in memory only.
// Usage: Ranges.java <bytes> <hex> <hex> ...
public class Ranges extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    long back = Long.parseLong(a[0]);
    for (int k = 1; k < a.length; ++k) {
      Address end = toAddr(Long.parseLong(a[k], 16));
      Address ad = end.subtract(back);
      println("== " + a[k]);
      while (ad.compareTo(end) < 0) {
        Instruction i = getInstructionAt(ad);
        if (i == null) { disassemble(ad); i = getInstructionAt(ad); }
        if (i == null) { println(String.format("  %s  .word 0x%04x", ad, getShort(ad) & 0xffff)); ad = ad.add(2); continue; }
        println(String.format("  %s  %s", i.getAddress(), i));
        ad = ad.add(i.getLength());
      }
    }
  }
}
