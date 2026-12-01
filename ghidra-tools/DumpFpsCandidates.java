import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Data;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.Listing;
import ghidra.program.model.symbol.Reference;
import ghidra.program.model.symbol.ReferenceIterator;
import ghidra.program.model.symbol.Symbol;
import ghidra.program.model.symbol.SymbolIterator;

public class DumpFpsCandidates extends GhidraScript {
    private static final String[] TERMS = {
        "fps", "vsync", "vertical sync", "refresh", "frame rate",
        "framerate", "frame limit", "fps limit"
    };

    private boolean matches(String text) {
        String lower = text.toLowerCase();
        for (String term : TERMS) {
            if (lower.contains(term)) return true;
        }
        return false;
    }

    @Override
    public void run() throws Exception {
        println("=== PROGRAM === " + currentProgram.getName());
        println("Image base: " + currentProgram.getImageBase());
        println("=== MATCHING DEFINED DATA ===");
        Listing listing = currentProgram.getListing();
        int dataCount = 0;
        for (Data data : listing.getDefinedData(true)) {
            String value = data.getDefaultValueRepresentation();
            if (value != null && matches(value)) {
                println(data.getAddress() + " | " + value);
                dataCount++;
                if (dataCount >= 1000) break;
            }
        }
        println("matching_data_count=" + dataCount);

        println("=== IMPORTS AND CALLERS ===");
        int importCount = 0;
        SymbolIterator symbols = currentProgram.getSymbolTable().getAllSymbols(true);
        while (symbols.hasNext()) {
            Symbol symbol = symbols.next();
            if (!symbol.isExternal()) continue;
            String name = symbol.getName();
            String lowerName = name.toLowerCase();
            if (!(lowerName.contains("d3d") || lowerName.contains("time") ||
                  lowerName.contains("sleep") || lowerName.contains("wait") ||
                  lowerName.contains("clock") || lowerName.contains("frequency") ||
                  lowerName.contains("present") || lowerName.contains("refresh"))) continue;
            println("IMPORT " + symbol.getAddress() + " | " + name);
            importCount++;
            ReferenceIterator refs = currentProgram.getReferenceManager()
                .getReferencesTo(symbol.getAddress());
            while (refs.hasNext()) {
                Reference ref = refs.next();
                Function function = getFunctionContaining(ref.getFromAddress());
                if (function == null) {
                    println("  REF " + ref.getFromAddress());
                    continue;
                }
                println("  CALLER " + function.getEntryPoint() + " | " + function.getName());
                Instruction instruction = listing.getInstructionAt(function.getEntryPoint());
                int shown = 0;
                while (instruction != null && function.getBody().contains(instruction.getAddress())
                        && shown < 80) {
                    println("    " + instruction.getAddress() + "  " + instruction);
                    instruction = instruction.getNext();
                    shown++;
                }
            }
        }
        println("import_count=" + importCount);
    }
}
