import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;
import java.util.LinkedHashMap;
import java.util.Map;

public class FindField498 extends GhidraScript {
    @Override
    public void run() throws Exception {
        Map<String, Function> candidates = new LinkedHashMap<>();
        for (Function function : currentProgram.getFunctionManager().getFunctions(true)) {
            InstructionIterator instructions = currentProgram.getListing()
                .getInstructions(function.getBody(), true);
            while (instructions.hasNext()) {
                Instruction instruction = instructions.next();
                if (instruction.toString().contains("0x498")) {
                    candidates.put(function.getEntryPoint().toString(), function);
                    break;
                }
            }
        }
        println("candidate_function_count=" + candidates.size());
        for (Function function : candidates.values()) {
            println("=== FIELD 498 " + function.getEntryPoint() + " " + function.getName() + " ===");
            InstructionIterator instructions = currentProgram.getListing()
                .getInstructions(function.getBody(), true);
            while (instructions.hasNext()) {
                Instruction instruction = instructions.next();
                if (instruction.toString().contains("0x498")) {
                    println(instruction.getAddress() + " " + instruction);
                }
            }
        }
    }
}
