import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;
import java.util.ArrayDeque;

// args: <hex addr> <n before> <n after>; prints the instructions around an address (linear, both directions)
public class Back extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    Address ad = toAddr(Long.parseLong(a[0], 16));
    int before = Integer.parseInt(a[1]), after = Integer.parseInt(a[2]);
    Instruction i = getInstructionContaining(ad);
    if (i == null) { disassemble(ad); i = getInstructionContaining(ad); }
    if (i == null) { println("no instruction at " + ad); return; }
    ArrayDeque<Instruction> pre = new ArrayDeque<>();
    Instruction p = i.getPrevious();
    for (int n = 0; n < before && p != null; n++) { pre.addFirst(p); p = p.getPrevious(); }
    for (Instruction x : pre) println(String.format("  %s  %s", x.getAddress(), x));
    println("  ---- target ----");
    Instruction q = i;
    for (int n = 0; n <= after && q != null; n++) { println(String.format("  %s  %s", q.getAddress(), q)); q = q.getNext(); }
  }
}
