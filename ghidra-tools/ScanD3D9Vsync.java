import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;
import ghidra.program.model.symbol.Reference;
import ghidra.program.model.symbol.ReferenceIterator;
import ghidra.program.model.symbol.Symbol;
import ghidra.program.model.symbol.SymbolIterator;

public class ScanD3D9Vsync extends GhidraScript {
    @Override
    public void run() throws Exception {
        SymbolIterator symbols = currentProgram.getSymbolTable().getAllSymbols(true);
        while (symbols.hasNext()) {
            Symbol symbol = symbols.next();
            String name = symbol.getName();
            String lower = name.toLowerCase();
            if (lower.contains("direct3d") || lower.contains("d3d9") || lower.contains("createdevice") || lower.equals("present") || lower.equals("sleep") || lower.contains("createthread") || lower.equals("waitforsingleobject")) {
                println("SYMBOL " + symbol.getAddress() + " " + name);
                ReferenceIterator refs = currentProgram.getReferenceManager().getReferencesTo(symbol.getAddress());
                while (refs.hasNext()) {
                    Reference ref = refs.next();
                    Function function = getFunctionContaining(ref.getFromAddress());
                    println("  REF " + ref.getFromAddress() + " function=" +
                        (function == null ? "none" : function.getEntryPoint() + " " + function.getName()));
                }
            }
        }

        int hits = 0;
        InstructionIterator instructions = currentProgram.getListing().getInstructions(currentProgram.getMinAddress(), true);
        while (instructions.hasNext()) {
            Instruction instruction = instructions.next();
            String text = instruction.toString().toLowerCase();
            if (text.contains("80000000") || text.contains("-0x80000000")) {
                Function function = getFunctionContaining(instruction.getAddress());
                println("IMM " + instruction.getAddress() + " " + instruction + " function=" +
                    (function == null ? "none" : function.getEntryPoint() + " " + function.getName()));
                hits++;
                if (hits >= 150) break;
            }
        }
        println("Immediate matches printed: " + hits);
    }
}
