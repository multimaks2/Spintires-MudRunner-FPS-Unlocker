import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;

public class InspectCameraDelta extends GhidraScript {
    @Override
    public void run() throws Exception {
        Address start = toAddr(0x1406ab2f0L);
        Function function = getFunctionAt(start);
        if (function == null) {
            println("Camera function not found at " + start);
            return;
        }
        Address end = function.getBody().getMaxAddress();
        println("Function range: " + start + " - " + end);
        InstructionIterator instructions = currentProgram.getListing().getInstructions(start, true);
        while (instructions.hasNext()) {
            Instruction instruction = instructions.next();
            if (instruction.getAddress().compareTo(end) > 0) break;
            println(instruction.getAddress() + " " + instruction);
        }
    }
}
