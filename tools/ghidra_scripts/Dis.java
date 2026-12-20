import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.symbol.Reference;

// args: <hex addr> <max instr> ; follows fall-through only, stops at rts/rte.
public class Dis extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    Address ad = toAddr(Long.parseLong(a[0], 16));
    int max = Integer.parseInt(a[1]);
    if (getInstructionAt(ad) == null) disassemble(ad);  // in-memory only (project opened read-only)
    Instruction i = getInstructionAt(ad);
    for (int n = 0; n < max && i != null; n++) {
      println(String.format("  %s  %s", i.getAddress(), i));
      String mn = i.getMnemonicString();
      if (mn.startsWith("rts") || mn.startsWith("rte")) break;
      i = i.getNext();
    }
  }
}
