import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;

public class InspectPatchSite extends GhidraScript {
    @Override
    public void run() throws Exception {
        long start = 0x1407defb0L;
        long end = 0x1407defd0L;
        InstructionIterator instructions = currentProgram.getListing()
            .getInstructions(toAddr(start), true);
        while (instructions.hasNext()) {
            Instruction instruction = instructions.next();
            if (instruction.getAddress().getOffset() >= end) break;
            byte[] bytes = instruction.getBytes();
            StringBuilder hex = new StringBuilder();
            for (byte value : bytes) hex.append(String.format("%02X ", value & 0xff));
            println(instruction.getAddress() + " [" + hex.toString().trim() + "] " + instruction);
        }
    }
}
