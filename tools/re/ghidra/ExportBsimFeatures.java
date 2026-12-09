// Writes <output folder>/<program name>.jsonl: one JSON line per function (not thunks or externals)
// with its entry, name, size, instruction and basic-block counts, a hash of its mnemonics, its
// callees and its BSim feature hashes (decompiler signature settings 0x4d, as BSim uses). Read by
// tools/re/bsim_match.py and vtable_match.py; run through tools/re/bsim_export.ps1.
// Headless: -postScript ExportBsimFeatures.java <output folder>
//@category BSim
import java.io.File;
import java.io.PrintWriter;
import java.util.TreeSet;

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.signature.SignatureResult;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.block.BasicBlockModel;
import ghidra.program.model.block.CodeBlockIterator;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;

public class ExportBsimFeatures extends GhidraScript {
	@Override
	public void run() throws Exception {
		String[] args = getScriptArgs();
		File dir = new File(args.length > 0 ? args[0] : ".");
		dir.mkdirs();
		File out = new File(dir, currentProgram.getName() + ".jsonl");
		DecompInterface decompiler = new DecompInterface();
		decompiler.setOptions(new DecompileOptions());
		decompiler.toggleSyntaxTree(false);
		decompiler.setSignatureSettings(0x4d);
		if (!decompiler.openProgram(currentProgram)) {
			println("cannot open the decompiler: " + decompiler.getLastMessage());
			return;
		}
		BasicBlockModel blocks = new BasicBlockModel(currentProgram);
		int n = 0;
		try (PrintWriter w = new PrintWriter(out, "UTF-8")) {
			FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
			while (it.hasNext() && !monitor.isCancelled()) {
				Function f = it.next();
				if (f.isExternal() || f.isThunk()) continue;
				StringBuilder mnemonics = new StringBuilder();
				int insns = 0;
				InstructionIterator ii = currentProgram.getListing().getInstructions(f.getBody(), true);
				while (ii.hasNext()) {
					Instruction in = ii.next();
					mnemonics.append(in.getMnemonicString()).append(' ');
					insns++;
				}
				int bbs = 0;
				CodeBlockIterator bi = blocks.getCodeBlocksContaining(f.getBody(), monitor);
				while (bi.hasNext()) {
					bi.next();
					bbs++;
				}
				// sorted, so the same program always gives the same file
				TreeSet<String> called = new TreeSet<>();
				for (Function c : f.getCalledFunctions(monitor)) called.add(c.getEntryPoint().toString());
				StringBuilder callees = new StringBuilder();
				for (String c : called) {
					if (callees.length() > 0) callees.append(',');
					callees.append('"').append(c).append('"');
				}
				StringBuilder features = new StringBuilder();
				SignatureResult sig = decompiler.generateSignatures(f, false, 30, monitor);
				if (sig != null && sig.features != null) {
					for (int feature : sig.features) {
						if (features.length() > 0) features.append(',');
						features.append(feature);
					}
				}
				w.printf("{\"entry\":\"%s\",\"name\":\"%s\",\"size\":%d,\"insns\":%d,\"bbs\":%d,\"mnem\":%d,\"callees\":[%s],\"features\":[%s]}%n",
					f.getEntryPoint().toString(), f.getName().replace("\\", "\\\\").replace("\"", "\\\""),
					f.getBody().getNumAddresses(), insns, bbs, mnemonics.toString().hashCode(), callees, features);
				n++;
			}
		}
		finally {
			decompiler.closeProgram();
			decompiler.dispose();
		}
		println("exported " + n + " functions to " + out);
	}
}
