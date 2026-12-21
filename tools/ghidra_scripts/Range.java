import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;

// args: <hex start> <hex end>; disassembles the range linearly, forcing code Ghidra did not reach (in memory only).
public class Range extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    Address ad = toAddr(Long.parseLong(a[0], 16));
    Address end = toAddr(Long.parseLong(a[1], 16));
    while (ad.compareTo(end) < 0) {
      Instruction i = getInstructionAt(ad);
      if (i == null) {
        disassemble(ad);
        i = getInstructionAt(ad);
      }
      if (i == null) {
        println(String.format("  %s  .word 0x%04x", ad, getShort(ad) & 0xffff));
        ad = ad.add(2);
        continue;
      }
      println(String.format("  %s  %s", i.getAddress(), i));
      ad = ad.add(i.getLength());
    }
  }
}
