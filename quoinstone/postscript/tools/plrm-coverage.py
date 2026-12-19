"""Join Adobe PLRM third edition §8.1 names to guide, source, SDK and VM evidence."""
import argparse
import csv
from pathlib import Path
import re
import subprocess
import sys


# Transcribed by category from printed pages 508–523. Repeat a name once
# in each category where it occurs (e.g. copy), rather than once per overload.
SUMMARY = (
    ("508", "Operand stack", "pop exch dup copy index roll clear count mark cleartomark counttomark"),
    ("508–509", "Arithmetic and math", """
        add div idiv mod mul sub abs neg ceiling floor round truncate sqrt atan
        cos sin exp ln log rand srand rrand
    """),
    ("509", "Array", "array [ ] length get put getinterval putinterval astore aload copy forall"),
    ("509", "Packed array", "packedarray setpacking currentpacking length get getinterval aload copy forall"),
    ("510", "Dictionary", """
        dict << >> length maxlength begin end def load store get put undef known where
        copy forall currentdict errordict $error systemdict userdict globaldict statusdict
        countdictstack dictstack cleardictstack
    """),
    ("511", "String", "string length get put getinterval putinterval copy forall anchorsearch search token"),
    ("511", "Relational, Boolean, and bitwise", "eq ne ge gt le lt and not or xor true false bitshift"),
    ("512", "Control", "exec if ifelse for repeat loop exit stop stopped countexecstack execstack quit start"),
    ("512", "Type, attribute, and conversion", "type cvlit cvx xcheck executeonly noaccess readonly rcheck wcheck cvi cvn cvr cvrs cvs"),
    ("513–514", "File", """
        file filter closefile read write readhexstring writehexstring readstring writestring
        readline token bytesavailable flush flushfile resetfile status run currentfile
        deletefile renamefile filenameforall setfileposition fileposition print = == stack
        pstack printobject writeobject setobjectformat currentobjectformat
    """),
    ("514", "Resource", "defineresource undefineresource findresource findcolorrendering resourcestatus resourceforall"),
    ("514", "Virtual memory", "save restore setglobal currentglobal gcheck startjob defineuserobject execuserobject undefineuserobject UserObjects"),
    ("515", "Miscellaneous", "bind null version realtime usertime languagelevel product revision serialnumber executive echo prompt"),
    ("515–516", "Graphics state (device-independent)", """
        gsave grestore clipsave cliprestore grestoreall initgraphics gstate setgstate
        currentgstate setlinewidth currentlinewidth setlinecap currentlinecap setlinejoin
        currentlinejoin setmiterlimit currentmiterlimit setstrokeadjust currentstrokeadjust
        setdash currentdash setcolorspace currentcolorspace setcolor currentcolor setgray
        currentgray sethsbcolor currenthsbcolor setrgbcolor currentrgbcolor setcmykcolor currentcmykcolor
    """),
    ("516–517", "Graphics state (device-dependent)", """
        sethalftone currenthalftone setscreen currentscreen setcolorscreen currentcolorscreen
        settransfer currenttransfer setcolortransfer currentcolortransfer setblackgeneration
        currentblackgeneration setundercolorremoval currentundercolorremoval setcolorrendering
        currentcolorrendering setflat currentflat setoverprint currentoverprint setsmoothness currentsmoothness
    """),
    ("517–518", "Coordinate system and matrix", """
        matrix initmatrix identmatrix defaultmatrix currentmatrix setmatrix translate scale rotate
        concat concatmatrix transform dtransform itransform idtransform invertmatrix
    """),
    ("518–519", "Path construction", """
        newpath currentpoint moveto rmoveto lineto rlineto arc arcn arct arcto curveto
        rcurveto closepath flattenpath reversepath strokepath ustrokepath charpath uappend
        clippath setbbox pathbbox pathforall upath initclip clip eoclip rectclip ucache
    """),
    ("519–520", "Painting", "erasepage stroke fill eofill rectstroke rectfill ustroke ufill ueofill shfill image colorimage imagemask"),
    ("520", "Insideness testing", "infill ineofill inufill inueofill instroke inustroke"),
    ("520", "Form and pattern", "makepattern setpattern execform"),
    ("521", "Device setup and output", "showpage copypage setpagedevice currentpagedevice nulldevice"),
    ("521–522", "Glyph and font", """
        definefont composefont undefinefont findfont scalefont makefont setfont rootfont currentfont
        selectfont show ashow widthshow awidthshow xshow xyshow yshow glyphshow stringwidth cshow kshow
        FontDirectory GlobalFontDirectory StandardEncoding ISOLatin1Encoding findencoding setcachedevice
        setcachedevice2 setcharwidth
    """),
    ("522–523", "Interpreter parameter", """
        setsystemparams currentsystemparams setuserparams currentuserparams setdevparams currentdevparams
        vmreclaim setvmthreshold vmstatus cachestatus setcachelimit setcacheparams currentcacheparams
        setucacheparams ucachestatus
    """),
    ("523", "Errors", """
        configurationerror dictfull dictstackoverflow dictstackunderflow execstackoverflow handleerror
        interrupt invalidaccess invalidexit invalidfileaccess invalidfont invalidrestore ioerror limitcheck
        nocurrentpoint rangecheck stackoverflow stackunderflow syntaxerror timeout typecheck undefined
        undefinedfilename undefinedresource undefinedresult unmatchedmark unregistered VMerror
    """),
)

DEBUG_OUTPUT = {"=", "==", "stack", "pstack"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sdk_probe", type=Path, help="built postscript_debug-output test executable")
    args = parser.parse_args()
    project = Path(__file__).resolve().parents[1]
    audit = subprocess.check_output([sys.executable, project / "tools/audit.py"], text=True)
    guides = {row["operator"]: row for row in csv.DictReader(audit.splitlines(), delimiter="\t")}
    modules = {}
    for path in sorted((project / "Commands").glob("*.lua")):
        name, = re.findall(r'^\{!PSCommand#apply:"([^"]+)"\}', path.read_text(), re.MULTILINE)
        if name in modules:
            raise ValueError(f"duplicate module for {name}: {path}")
        modules[name] = path.relative_to(project).as_posix()

    rows = [(pages, group, name) for pages, group, names in SUMMARY for name in names.split()]
    names = {name for _, _, name in rows}
    rows.extend(("", "Outside §8.1", name) for name in sorted((guides.keys() | modules.keys()) - names))
    names = sorted({name for _, _, name in rows})
    probe = subprocess.check_output([args.sdk_probe.resolve(), "--inventory"],
                                    text=True, input="\n".join(names) + "\n")
    runtime = {}
    for row in probe.splitlines():
        name, catalog, binding = row.split("\t")
        runtime[name] = (catalog, binding)
    if sorted(runtime) != names:
        raise ValueError("SDK probe did not report all requested names")

    writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    writer.writerow(("plrm_pages", "category", "name", "guide_page", "guide_stamp",
                     "source_module", "sdk_catalog", "fresh_vm_binding", "behavior_evidence"))
    for pages, group, name in rows:
        guide = guides.get(name)
        stamp = guide["status"] if guide else "no-page"
        catalog, binding = runtime[name]
        evidence = ("debug-output tests; see docs/plrm-coverage.md" if name in DEBUG_OUTPUT
                    else "not assessed in this inventory")
        writer.writerow((pages, group, name, guide["slug"] if guide else "", stamp,
                         modules.get(name, ""), catalog, binding, evidence))


if __name__ == "__main__":
    main()
