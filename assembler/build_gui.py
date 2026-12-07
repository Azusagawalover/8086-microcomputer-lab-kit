"""Build the native Win32 x86 assembler using an external Tiny C Compiler."""

import argparse
from pathlib import Path
import shutil
import struct
import subprocess
from tempfile import TemporaryDirectory


HERE = Path(__file__).resolve().parent
GUI_SOURCES = (
    "gui.c", "theme.c", "engine.c", "assist.c", "parameters.c", "project.c",
    "parts.c", "part_io.c", "part_time.c", "part_display.c", "part_analog.c", "parts_dialog.c",
    "lab_presets.c", "peer_presets.c",
    "projectcompare.c", "workbench.c", "wireview.c", "timeline.c", "labguide.c",
    "benchcheck.c", "legacy.c", "offlineasm.c", "questiongui.c", "taskbuild.c",
    "taskdigital.c", "tasktimer.c", "taskanalog.c", "taskparse.c", "taskmodel.c",
    "taskmerge.c", "taskloc.c", "combogui.c", "combo.c", "combo_examples.c",
    "comboactions.c", "comboblocks.c", "comboclocks.c", "combodevices.c",
    "combomodel.c", "comboparse.c", "comboplay.c", "comboreview.c", "comboroutes.c",
    "comboschedule.c", "combosequence.c", "combovars.c", "comboworkflow.c",
    "combodelays.c", "combodisplayforms.c", "comboexternal.c",
    "comboadcbatch.c", "comboadctime.c", "combodacplay.c", "combosramrecords.c",
    "combosramindexed.c", "combosramcapture.c", "combosramread.c",
    "combocompare.c", "comboarith.c",
    "combogestures.c", "combogestureasm.c",
    "comboperiodic.c", "comboperiodicasm.c", "combomodes.c",
    "comboreuse.c", "comboplaydraft.c",
    "comboadcband.c", "combokeysequence.c", "comboruntimestate.c",
    "combodacedit.c", "combodacinput.c", "combodacprompt.c", "combonames.c",
)


def build(tcc, output):
    output = output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    compiler = shutil.which(tcc)
    if compiler is None:
        raise SystemExit("Cannot find TinyCC. Pass --tcc with the path to its x86 executable.")
    compiler = Path(compiler).resolve()
    with TemporaryDirectory(prefix="microasm-build-", dir=output.parent) as directory:
        candidate = Path(directory) / "ASM_GUI.EXE"
        subprocess.run(
            [str(compiler), "-std=c89", "-Wall", "-Werror", "-Wl,-subsystem=windows",
             "-o", str(candidate), *GUI_SOURCES, "-lcomdlg32", "-lshell32", "-lgdi32"],
            cwd=HERE, check=True,
        )
        data = candidate.read_bytes()
        offset = struct.unpack_from("<I", data, 0x3C)[0]
        if data[offset:offset + 6] != b"PE\0\0L\1":
            raise SystemExit("TinyCC must produce a Win32 x86 executable.")
        candidate.replace(output)
    print(f"Built {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tcc", default="tcc.exe", help="x86 TinyCC executable")
    parser.add_argument("--output", type=Path, default=HERE / "build" / "ASM_GUI.EXE")
    args = parser.parse_args()
    build(args.tcc, args.output)
