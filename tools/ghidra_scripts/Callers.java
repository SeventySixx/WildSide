import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.symbol.Reference;

// args: <hex target> [n previous instructions=3]; one line per caller: "from: prev | prev | CALL"
public class Callers extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    Address t = toAddr(Long.parseLong(a[0], 16));
    int n = a.length > 1 ? Integer.parseInt(a[1]) : 3;
    int count = 0;
    for (Reference r : getReferencesTo(t)) {
      Instruction i = getInstructionAt(r.getFromAddress());
      if (i == null) continue;
      StringBuilder sb = new StringBuilder();
      Instruction p = i;
      java.util.ArrayDeque<String> pre = new java.util.ArrayDeque<>();
      for (int k = 0; k < n; k++) { p = p.getPrevious(); if (p == null) break; pre.addFirst(p.toString()); }
      for (String s : pre) sb.append(s).append(" | ");
      println(String.format("%s: %s%s", i.getAddress(), sb, i));
      count++;
    }
    println("CALLERS " + count);
  }
}
