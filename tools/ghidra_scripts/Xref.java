import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.symbol.Reference;

// args: hex addresses ; prints every reference to each
public class Xref extends GhidraScript {
  public void run() throws Exception {
    for (String s : getScriptArgs()) {
      Address ad = toAddr(Long.parseLong(s, 16));
      println("XREFS to " + ad);
      for (Reference r : getReferencesTo(ad))
        println(String.format("  from %s  %s  %s", r.getFromAddress(), r.getReferenceType(),
            getInstructionAt(r.getFromAddress())));
    }
  }
}
