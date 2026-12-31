import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;

// args: <hex from> <hex to> [<hex from> <hex to> ...] ; linear listing, also where nothing was analysed.
public class Lin extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    for (int k = 0; k + 1 < a.length; k += 2) {
      Address at = toAddr(Long.parseLong(a[k], 16)), end = toAddr(Long.parseLong(a[k + 1], 16));
      println("== " + a[k]);
      while (at.compareTo(end) < 0) {
        Instruction i = getInstructionAt(at);
        if (i == null) { disassemble(at); i = getInstructionAt(at); }  // in-memory only
        if (i == null) { println(String.format("  %s  dc.w %04x", at, getShort(at) & 0xffff)); at = at.add(2); continue; }
        println(String.format("  %s  %s", at, i));
        at = at.add(i.getLength());
      }
    }
  }
}
