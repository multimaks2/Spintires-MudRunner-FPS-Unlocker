import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;

public class DumpFrameLoop extends GhidraScript {
    @Override
    public void run() throws Exception {
        Function function = getFunctionAt(toAddr(0x14090cce0L));
        if (function == null) {
            println("FRAME LOOP FUNCTION NOT FOUND");
            return;
        }
        println("FUNCTION " + function.getName() + " BODY " + function.getBody());
        InstructionIterator instructions = currentProgram.getListing()
            .getInstructions(function.getBody(), true);
        while (instructions.hasNext()) {
            Instruction instruction = instructions.next();
            println(instruction.getAddress() + " " + instruction);
        }
    }
}
