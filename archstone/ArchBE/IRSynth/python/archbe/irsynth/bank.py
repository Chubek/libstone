"""Generate a multi-pattern C99 selector from independent BESynth certificates."""
from __future__ import annotations
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import shutil
import tempfile

from .backend import BackendBundle, IRSynth, NAME, MAX_FILE, canonical, fail, fingerprint


@dataclass(frozen=True)
class SelectorBank:
    files: dict[str, bytes]

    def write(self,directory):
        root=Path(directory)
        if root.exists():fail("bank directory already exists")
        root.parent.mkdir(parents=True,exist_ok=True)
        tmp=Path(tempfile.mkdtemp(prefix=".archbe-bank-",dir=root.parent))
        try:
            for path,data in self.files.items():
                p=PurePosixPath(path)
                if p.is_absolute() or ".." in p.parts or len(data)>MAX_FILE:
                    fail("unsafe bank path")
                dest=tmp/path;dest.parent.mkdir(parents=True,exist_ok=True);dest.write_bytes(data)
            tmp.rename(root)
        finally:
            if tmp.exists():shutil.rmtree(tmp)

    @staticmethod
    def load(directory):
        root=Path(directory);files={}
        for p in root.rglob("*"):
            if p.is_symlink():fail("bank contains symlink")
            if p.is_dir():continue
            if not p.is_file() or p.stat().st_size>MAX_FILE or len(files)>=2048:fail("invalid bank entry")
            files[p.relative_to(root).as_posix()]=p.read_bytes()
        return SelectorBank(files)


def _derive(db, rules):
    if not rules or len(rules)>64:fail("bank size outside [1,64]")
    files={}
    entries=[]
    sources=['#include "Bank.h"']
    cases=[]
    eval_cases=[]
    for idx,(name,bundle) in enumerate(rules):
        if not isinstance(name,str) or not NAME.fullmatch(name) or name in entries:
            fail("invalid/duplicate bank rule name")
        entries.append(name)
        prefix=f"rules/{idx:02d}-{name}/"
        for path,data in bundle.files.items():files[prefix+path]=data
        src=bundle.files["Selector.c"].decode("ascii")
        # Rename precisely the public symbols, not arbitrary source text.
        src=re.sub(r"\barchbe_(match|eval|code_size|code|live_ins|live_in_count|result_register)\b",rf"archbe_r{idx}_\1",src)
        sources.append(src)
        cases.append(f'  if(archbe_r{idx}_match(n,count,root,bindings,cap)){{out->rule={idx}u;out->code=archbe_r{idx}_code;out->size=archbe_r{idx}_code_size;out->live_ins=archbe_r{idx}_live_ins;out->live_in_count=archbe_r{idx}_live_in_count;out->result_register=archbe_r{idx}_result_register;return 1;}}')
        eval_cases.append(f'  case {idx}u: return archbe_r{idx}_eval(inputs,count,out);')
    sources+=['int archbe_bank_match(const struct archbe_node *n,size_t count,uint32_t root,uint32_t *bindings,size_t cap,struct archbe_match_result *out){',
              '  if(!out)return 0;',*cases,'  return 0;','}',
              'int archbe_bank_eval(size_t rule,const uint64_t *inputs,size_t count,uint64_t *out){',
              '  switch(rule){',*eval_cases,'  default:return 0;','  }','}']
    files["Selector.h"]=rules[0][1].files["Selector.h"]
    files["Bank.h"]=b"""#ifndef ARCHBE_BANK_H
#define ARCHBE_BANK_H
#include "Selector.h"
struct archbe_match_result { size_t rule; const unsigned char *code; size_t size; const struct archbe_live_in *live_ins; size_t live_in_count; uint32_t result_register; };
/* First matching rule in the bank's explicit priority order. */
int archbe_bank_match(const struct archbe_node *,size_t,uint32_t,uint32_t *,size_t,struct archbe_match_result *);
int archbe_bank_eval(size_t,const uint64_t *,size_t,uint64_t *);
#endif
"""
    files["Bank.c"]=("\n".join(sources)+"\n").encode("ascii")
    files["Bank.json"]=canonical({"schema":"archbe-bank/1","target_sha256":fingerprint(db),
                                  "priority":entries,"files":{k:hashlib.sha256(v).hexdigest() for k,v in sorted(files.items())}})+b"\n"
    return SelectorBank(files)


def synthesize_bank(sdk:IRSynth,db,queries,*,profile=None,extension=None):
    """Query list: {name,inputs,goal,constants?,height?,rules?,operations?,registers?,literal_policy?}."""
    if not isinstance(queries,list) or not 1<=len(queries)<=64:fail("invalid bank queries")
    rules=[]
    seen=set()
    for q in queries:
        if not isinstance(q,dict) or set(q)-{"name","inputs","goal","constants","height","rules","operations","registers","literal_policy"}:
            fail("invalid bank query")
        n=q.get("name")
        if not isinstance(n,str) or not NAME.fullmatch(n) or n in seen:fail("invalid/duplicate rule name")
        seen.add(n)
        bundle=sdk.synthesize(db,**{k:v for k,v in q.items() if k!="name"},profile=profile,extension=extension)
        sdk.verify(db,bundle)
        rules.append((n,bundle))
    return _derive(db,rules)


def verify_bank(sdk:IRSynth,db,bank,*,expected_priority=None):
    try:
        index=json.loads(bank.files["Bank.json"])
        order=index["priority"]
    except (ValueError,TypeError,KeyError) as exc:fail(f"invalid bank index: {exc}")
    if not isinstance(order,list) or not 1<=len(order)<=64 or any(not isinstance(n,str) or not NAME.fullmatch(n) for n in order):
        fail("bad bank priority")
    if len(set(order))!=len(order) or expected_priority is not None and order!=expected_priority:fail("bank priority mismatch")
    rules=[]
    for i,name in enumerate(order):
        prefix=f"rules/{i:02d}-{name}/"
        b=BackendBundle({p.removeprefix(prefix):data for p,data in bank.files.items() if p.startswith(prefix)})
        sdk.verify(db,b);rules.append((name,b))
    if _derive(db,rules).files!=bank.files:fail("bank generated code/manifest mismatch")
    return True
