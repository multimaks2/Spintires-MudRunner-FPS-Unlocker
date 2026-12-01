import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;

public class DecompileSettings extends GhidraScript {
    @Override
    public void run() throws Exception {
        long[] targets = {0x14014acc0L, 0x140811240L};
        DecompInterface decompiler = new DecompInterface();
        decompiler.openProgram(currentProgram);
        for (long value : targets) {
            Function function = getFunctionAt(toAddr(value));
            println("=== TARGET " + toAddr(value) + " ===");
            if (function == null) {
                println("No function at address");
                continue;
            }
            println("Function " + function.getName() + " body=" + function.getBody());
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
