import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Reference;
import ghidra.program.model.symbol.ReferenceIterator;
import java.util.LinkedHashMap;
import java.util.Map;

public class FindVsyncRefs extends GhidraScript {
    @Override
    public void run() throws Exception {
        long[] targets = {0x140a17f30L, 0x140a18370L};
        Map<String, Function> functions = new LinkedHashMap<>();
        for (long value : targets) {
            Address address = toAddr(value);
            println("=== STRING XREFS " + address + " ===");
            ReferenceIterator refs = currentProgram.getReferenceManager().getReferencesTo(address);
            while (refs.hasNext()) {
                Reference ref = refs.next();
                Function fn = getFunctionContaining(ref.getFromAddress());
                println("REF " + ref.getFromAddress() + " function=" +
                    (fn == null ? "none" : fn.getEntryPoint() + " " + fn.getName()));
                if (fn != null) functions.put(fn.getEntryPoint().toString(), fn);
            }
        }
        DecompInterface decompiler = new DecompInterface();
        decompiler.openProgram(currentProgram);
        for (Function function : functions.values()) {
            println("=== DECOMPILE " + function.getEntryPoint() + " " + function.getName() + " ===");
            DecompileResults result = decompiler.decompileFunction(function, 60, monitor);
            if (result.decompileCompleted() && result.getDecompiledFunction() != null) {
                println(result.getDecompiledFunction().getC());
            } else {
                println("DECOMPILER ERROR: " + result.getErrorMessage());
            }
        }
        decompiler.dispose();
    }
}
