import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Data;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Reference;
import ghidra.program.model.symbol.ReferenceIterator;

public class InspectConstants extends GhidraScript {
    @Override
    public void run() throws Exception {
        long[] values = {0x140a51680L, 0x140a518fcL, 0x140a51d74L};
        for (long value : values) {
            Address address = toAddr(value);
            Data data = currentProgram.getListing().getDataAt(address);
            println("=== CONSTANT " + address + " ===");
            if (data == null) {
                println("No defined data; bytes=" + getBytes(address, 16));
            } else {
                println("type=" + data.getDataType() + " value=" + data.getDefaultValueRepresentation());
            }
            ReferenceIterator refs = currentProgram.getReferenceManager().getReferencesTo(address);
            while (refs.hasNext()) {
                Reference ref = refs.next();
                Function fn = getFunctionContaining(ref.getFromAddress());
                println("REF " + ref.getFromAddress() + " function=" +
                    (fn == null ? "none" : fn.getEntryPoint() + " " + fn.getName()));
            }
        }
    }
}
