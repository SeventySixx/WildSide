import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;
import java.util.regex.Pattern;

// args: <java regex> [max matches]; prints "addr  instruction" for every instruction whose text matches.
public class Grep extends GhidraScript {
  public void run() throws Exception {
    String[] a = getScriptArgs();
    Pattern p = Pattern.compile(a[0]);
    int max = a.length > 1 ? Integer.parseInt(a[1]) : 200, n = 0;
    InstructionIterator it = currentProgram.getListing().getInstructions(true);
    while (it.hasNext() && n < max) {
      Instruction i = it.next();
      if (p.matcher(i.toString()).find()) { println(String.format("  %s  %s", i.getAddress(), i)); n++; }
    }
    println("MATCHES " + n);
  }
}
