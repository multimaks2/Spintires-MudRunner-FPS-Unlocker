import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Reference;
import ghidra.program.model.symbol.ReferenceIterator;
import java.util.LinkedHashMap;
import java.util.Map;

public class FindVsyncGetter extends GhidraScript {
    @Override
    public void run() throws Exception {
        Address getter = toAddr(0x14014ad10L);
        Map<String, Function> callers = new LinkedHashMap<>();
        ReferenceIterator refs = currentProgram.getReferenceManager().getReferencesTo(getter);
        while (refs.hasNext()) {
            Reference ref = refs.next();
            Function function = getFunctionContaining(ref.getFromAddress());
            println("CALL " + ref.getFromAddress() + " function=" +
                (function == null ? "none" : function.getEntryPoint() + " " + function.getName()));
            if (function != null) callers.put(function.getEntryPoint().toString(), function);
        }
        DecompInterface decompiler = new DecompInterface();
        decompiler.openProgram(currentProgram);
        for (Function function : callers.values()) {
            println("=== GETTER CALLER " + function.getEntryPoint() + " " + function.getName() + " ===");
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
