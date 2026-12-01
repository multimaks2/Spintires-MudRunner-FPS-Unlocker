import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.address.AddressSet;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;
import ghidra.program.model.symbol.Reference;
import ghidra.program.model.symbol.ReferenceIterator;

public class InspectVsyncPath extends GhidraScript {
    private void dumpFunction(long address, DecompInterface decompiler) throws Exception {
        Function function = currentProgram.getFunctionManager().getFunctionAt(toAddr(address));
        println("=== FUNCTION 0x" + Long.toHexString(address) + " ===");
        if (function == null) {
            println("No function defined at this address.");
            return;
        }
        println(function.getName() + " " + function.getEntryPoint());
        DecompileResults result = decompiler.decompileFunction(function, 60, monitor);
        if (result.decompileCompleted() && result.getDecompiledFunction() != null) {
            println(result.getDecompiledFunction().getC());
        } else {
            println("DECOMPILER ERROR: " + result.getErrorMessage());
        }
    }

    private void dumpReferences(long address) {
        Address target = toAddr(address);
        println("=== REFERENCES TO " + target + " ===");
        ReferenceIterator refs = currentProgram.getReferenceManager().getReferencesTo(target);
        while (refs.hasNext()) {
            Reference ref = refs.next();
            Address from = ref.getFromAddress();
            Function function = getFunctionContaining(from);
            println("REF " + from + " function=" +
                (function == null ? "none" : function.getEntryPoint() + " " + function.getName()));
            Address start = from.subtract(0x20);
            Address end = from.add(0x20);
            InstructionIterator instructions = currentProgram.getListing().getInstructions(new AddressSet(start, end), true);
            while (instructions.hasNext()) {
                Instruction instruction = instructions.next();
                println(instruction.getAddress() + " " + instruction);
            }
        }
    }

    @Override
    public void run() throws Exception {
        DecompInterface decompiler = new DecompInterface();
        decompiler.openProgram(currentProgram);
        dumpFunction(0x14014acc0L, decompiler);
        dumpFunction(0x14014ad10L, decompiler);
        dumpFunction(0x140811240L, decompiler);
        dumpFunction(0x140809710L, decompiler);
        dumpFunction(0x140147b00L, decompiler);
        dumpFunction(0x140816a30L, decompiler);
        dumpFunction(0x140816fa0L, decompiler);
        dumpFunction(0x140878eb0L, decompiler);
        dumpFunction(0x1407e1e70L, decompiler);
        dumpFunction(0x140811c00L, decompiler);
        dumpFunction(0x1409112c0L, decompiler);
        dumpFunction(0x14080bd70L, decompiler);
        dumpFunction(0x140814520L, decompiler);
        dumpFunction(0x1408147a0L, decompiler);
        dumpFunction(0x14083f200L, decompiler);
        dumpFunction(0x1408461d0L, decompiler);
        dumpFunction(0x14083dbe0L, decompiler);
        dumpFunction(0x14083e590L, decompiler);
        dumpFunction(0x14083e500L, decompiler);
        dumpFunction(0x1407e2440L, decompiler);
        dumpFunction(0x1407ee320L, decompiler);
        dumpFunction(0x1407f26d0L, decompiler);
        dumpFunction(0x14083d050L, decompiler);
        dumpFunction(0x1406afdc0L, decompiler);
        dumpFunction(0x1406d5410L, decompiler);
        dumpFunction(0x1406ccd90L, decompiler);
        dumpFunction(0x1407bb730L, decompiler);
        dumpFunction(0x1407ea5b0L, decompiler);
        dumpFunction(0x140847260L, decompiler);
        dumpFunction(0x140847390L, decompiler);
        dumpFunction(0x1406ab2f0L, decompiler);
        dumpFunction(0x1407b9110L, decompiler);
        dumpFunction(0x1407bd320L, decompiler);
        dumpFunction(0x1406afdc0L, decompiler);
        dumpFunction(0x1407daf10L, decompiler);
        dumpFunction(0x1407db7c0L, decompiler);
        dumpFunction(0x1407d9970L, decompiler);
        dumpFunction(0x1407dc8e0L, decompiler);
        dumpFunction(0x14021bd00L, decompiler);
        dumpFunction(0x1407e9670L, decompiler);
        dumpFunction(0x1407028a0L, decompiler);
        dumpFunction(0x1408628b0L, decompiler);
        dumpFunction(0x14087e950L, decompiler);
        dumpFunction(0x1408841e0L, decompiler);
        dumpFunction(0x140890910L, decompiler);
        dumpReferences(0x14014acc0L);
        dumpReferences(0x14014ad10L);
        dumpReferences(0x140811240L);
        dumpReferences(0x1407dde80L);
        dumpReferences(0x14083f200L);
        dumpReferences(0x1408841e0L);
        dumpReferences(0x14090cce0L);
        dumpReferences(0x140bb9388L);
        dumpReferences(0x140994018L);
        dumpReferences(0x140994FB8L);
        dumpReferences(0x140994F80L);
        dumpReferences(0x140bae1a8L);
        dumpReferences(0x140847390L);
        decompiler.dispose();
    }
}
