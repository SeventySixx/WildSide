import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Reference;

// args: hex addresses; prints the containing function (entry, size) and the callers of its entry
public class Func extends GhidraScript {
  public void run() throws Exception {
    for (String s : getScriptArgs()) {
      Address ad = toAddr(Long.parseLong(s, 16));
      Function f = getFunctionContaining(ad);
      if (f == null) { println("FUNC for " + ad + ": none"); continue; }
      println(String.format("FUNC for %s: entry %s size %d name %s", ad, f.getEntryPoint(), f.getBody().getNumAddresses(), f.getName()));
      int n = 0;
      for (Reference r : getReferencesTo(f.getEntryPoint())) {
        if (n++ < 25) println(String.format("   called from %s  %s", r.getFromAddress(), r.getReferenceType()));
      }
    }
  }
}
