import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;

public class DecompileCandidates extends GhidraScript {
    @Override
    public void run() throws Exception {
        long[] targets = {
            0x1408bfa90L, 0x14090cce0L, 0x1407dde80L,
            0x1407dc8e0L, 0x140814810L, 0x140814520L,
            0x1409120d0L, 0x140793a80L
        };
        DecompInterface decompiler = new DecompInterface();
        decompiler.openProgram(currentProgram);
        for (long value : targets) {
            Address entry = toAddr(value);
            Function function = getFunctionAt(entry);
            println("=== TARGET " + entry + " ===");
            if (function == null) {
                println("No function at address");
                continue;
            }
            println("Function " + function.getName() + " body=" + function.getBody());
            DecompileResults result = decompiler.decompileFunction(function, 60, monitor);
            if (!result.decompileCompleted() || result.getDecompiledFunction() == null) {
                println("DECOMPILER ERROR: " + result.getErrorMessage());
                continue;
            }
            println(result.getDecompiledFunction().getC());
        }
        decompiler.dispose();
    }
}
