// Decompiles the functions at the given addresses (hex, comma separated in script arg 0) and
// writes the C to the file in script arg 1. A function Ghidra did not find is created first
// (in memory only: the project is opened read-only). Used by tools/re/decompile_at.ps1.
//@category NeXAS
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import java.io.PrintWriter;

public class DecompileAt extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        DecompInterface dec = new DecompInterface();
        dec.openProgram(currentProgram);
        // Addresses: every argument but the last (each may also hold several, comma separated).
        StringBuilder all = new StringBuilder();
        for (int i = 0; i < args.length - 1; ++i) all.append(args[i]).append(',');
        try (PrintWriter out = new PrintWriter(args[args.length - 1], "UTF-8")) {
            for (String a : all.toString().split("[,\\s]+")) {
                if (a.trim().isEmpty()) continue;
                Address addr = toAddr(Long.parseLong(a.trim(), 16));
                Function f = getFunctionAt(addr);
                if (f == null) {
                    disassemble(addr);
                    f = createFunction(addr, null);
                }
                out.println("// ===== 0x" + a.trim());
                if (f == null) {
                    out.println("// (no function could be made here)");
                    continue;
                }
                DecompileResults r = dec.decompileFunction(f, 120, monitor);
                out.println(r.decompileCompleted() ? r.getDecompiledFunction().getC() : "// " + r.getErrorMessage());
            }
        }
        dec.dispose();
    }
}
