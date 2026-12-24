import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;

// Disassembles around each address, in memory only. Usage: Around.java <bytes before> <bytes after> <hex>...
public class Around extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    long back = Long.parseLong(a[0]), ahead = Long.parseLong(a[1]);
    for (int k = 2; k < a.length; ++k) {
      Address end = toAddr(Long.parseLong(a[k], 16));
      Address ad = end.subtract(back);
      println("== " + a[k]);
      while (ad.compareTo(end.add(ahead)) < 0) {
        Instruction i = getInstructionAt(ad);
        if (i == null) { disassemble(ad); i = getInstructionAt(ad); }
        if (i == null) { println(String.format("  %s  .word 0x%04x", ad, getShort(ad) & 0xffff)); ad = ad.add(2); continue; }
        println(String.format("  %s  %s", i.getAddress(), i));
        ad = ad.add(i.getLength());
      }
    }
  }
}
