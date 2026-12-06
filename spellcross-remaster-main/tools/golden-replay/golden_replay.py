#=============================================================================
# Spellcross Reloaded
# https://github.com/luboshorak/spellcross-reloaded
# CPAL-1.0 applies only to designated project-owned contributions.
# Previously granted MIT and third-party rights remain in force.
#=============================================================================
# The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
# Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
# The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
# The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
# Contributor: see docs/legal/AUTHORS.md and the Git history.
# SPDX-License-Identifier: CPAL-1.0
# Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.

"""Spellcross Reloaded: isolated, one-click Windows replay comparison."""
from __future__ import annotations
import configparser, datetime as dt, difflib, hashlib, json, os, queue, re, shutil, stat, subprocess, sys, tempfile, threading, uuid, zipfile
from pathlib import Path, PurePosixPath
from urllib.request import Request, urlopen
from urllib.parse import quote
import tkinter as tk
from tkinter import ttk, filedialog, messagebox
from tkinter.scrolledtext import ScrolledText

APP='Spellcross Golden Replay v4'
HOME=Path(os.environ.get('LOCALAPPDATA',str(Path.home())))/'SpellcrossGoldenReplay'
SETTINGS=HOME/'settings-v4.json'
V3=HOME/'settings-v3.json'
V2=HOME/'settings-v2.json'
BASELINE='0fdc4311c08695789ecd7ac237dfa92da606b81e'
OLD=HOME/'settings.json'
REPO='https://github.com/luboshorak/spellcross-reloaded.git'
API='https://api.github.com/repos/luboshorak/spellcross-reloaded'
GAME=Path('spellcross-remaster-main')
TESTS=GAME/'tests'
PROJECT=GAME/'source/spellcross_map_editor.vcxproj'
EXE=GAME/'builds/x64/Release/Spellcross.exe'
DATA_FILES=('COMMON.FS','T11.FS','PUST.FS','DEVAST.FS','UNITS.FSU','TEXTS.FS')
RUNS={'baseline-a','baseline-b','candidate-a','candidate-b'}
DEFAULT={'zip':'','commit':'main','save':'','saves':[],'retail_root':'','mode':'both','require_reaction':False,'expected_enhanced':'','expected_original':'','results_dir':''}
SUCCESS={'GOLDEN_MATCH','EQUIVALENCE_MATCH_NOT_GOLDEN'}

def read_json(p):
    try:
        v=json.loads(p.read_text(encoding='utf-8-sig')); return v if isinstance(v,dict) else {}
    except (OSError,ValueError): return {}

def write_json(p,v):
    p.parent.mkdir(parents=True,exist_ok=True)
    t=p.with_name(p.name+'.tmp'); t.write_text(json.dumps(v,indent=2,ensure_ascii=False)+'\n',encoding='utf-8'); t.replace(p)

def sha(p):
    h=hashlib.sha256()
    with p.open('rb') as f:
        for b in iter(lambda:f.read(1024*1024),b''): h.update(b)
    return h.hexdigest()

def load_cfg():
    old=read_json(OLD); new={**read_json(V2),**read_json(V3)}; current=read_json(SETTINGS); c=DEFAULT.copy()
    for key in ('save','mode','require_reaction','expected_enhanced','expected_original'):
        if isinstance(old.get(key),type(c[key])): c[key]=old[key]
    for key,val in new.items():
        if key in c and isinstance(val,type(c[key])): c[key]=val
    # v4 starts with generic (non-reaction-specific) batch testing.
    c['require_reaction']=False
    for key,val in current.items():
        if key in c and isinstance(val,type(c[key])): c[key]=val
    if 'saves' not in current and not c['saves'] and c['save']: c['saves']=[c['save']]
    c['saves']=[x for x in c['saves'] if isinstance(x,str)]
    return c

def valid_data(p): return p.is_dir() and all((p/n).is_file() for n in DATA_FILES)
def valid_cd(p): return p.is_dir() and (p/'INFO.FS').is_file()
def has_replay(exe):
    b=exe.read_bytes(); return b'--tactical-replay' in b or '--tactical-replay'.encode('utf-16-le') in b

def safe_extract(archive, dest):
    dest.mkdir(parents=True,exist_ok=False)
    with zipfile.ZipFile(archive) as z:
        seen=set()
        for info in z.infolist():
            name=info.filename.replace('\\','/'); parts=PurePosixPath(name).parts
            if not parts or name.startswith('/') or any(p in ('..','.') or ':' in p or p.endswith((' ','.')) for p in parts) or stat.S_ISLNK(info.external_attr>>16):
                raise ValueError('Nebezpečná cesta v ZIP: '+name)
            if any(re.match(r'^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|$)',p,re.I) for p in parts): raise ValueError('Nepovolený název v ZIP: '+name)
            key='/'.join(parts).casefold()
            if key in seen: raise ValueError('Duplicitní cesta v ZIP: '+name)
            seen.add(key)
            target=dest.joinpath(*parts)
            if info.is_dir(): target.mkdir(parents=True,exist_ok=True)
            else:
                target.parent.mkdir(parents=True,exist_ok=True)
                with z.open(info) as a,target.open('xb') as b: shutil.copyfileobj(a,b)

def baseline_info(root):
    exes=[p for p in root.rglob('*') if p.is_file() and p.name.lower()=='spellcross.exe']
    if len(exes)!=1: raise ValueError('ZIP musí obsahovat právě jeden herní Spellcross.exe.')
    exe=exes[0]; info=exe.parent/'symbols'/'build-info.txt'
    if not info.is_file(): raise ValueError('Referenční ZIP nemá symbols/build-info.txt. Nelze doložit jeho commit. Použij novější release ZIP s replay podporou.')
    text=info.read_text(encoding='utf-8-sig'); commit=re.search(r'^Git commit:\s*([0-9a-f]{40})\s*$',text,re.M|re.I); digest=re.search(r'^Spellcross\.exe SHA256:\s*([0-9a-f]{64})\s*$',text,re.M|re.I)
    if not commit or not digest or sha(exe).lower()!=digest[1].lower(): raise ValueError('Referenční ZIP nemá ověřitelný commit/EXE hash nebo hash nesouhlasí.')
    if not has_replay(exe): raise ValueError('Referenční Spellcross.exe nepodporuje --tactical-replay. Použij ZIP sestavený z commitu s replay runnerem (např. 0fdc431 nebo novější kompatibilní verzi).')
    aux=exe.parent/'data'
    if not (aux/'units.fsa').is_file(): raise ValueError('V referenčním ZIP chybí data/units.fsa.')
    return exe,commit[1].lower(),aux

def discover_retail(cfg,old,extra=()):
    # Reuse v1 paths first; never scan an entire drive or silently mix editions.
    if old.get('data') and old.get('cd'):
        d,c=Path(old['data']),Path(old['cd'])
        if not cfg.get('retail_root') and valid_data(d) and valid_cd(c): return d.resolve(),c.resolve()
    roots=[]
    def add(p):
        if p:
            p=Path(p).expanduser()
            if p.is_dir() and p not in roots: roots.append(p)
    add(cfg.get('retail_root'))
    if cfg.get('retail_root'):
        # Explicit choice must win over previous installation discovery.
        for r in list(roots):
            for d,c in ((r/'DATA',r/'CD'),(r,r),(r/'DATA',r),(r,r/'CD')):
                if valid_data(d) and valid_cd(c): return d.resolve(),c.resolve()
            try:
                for child in r.iterdir():
                    if child.is_dir() and valid_data(child/'DATA') and valid_cd(child/'CD'): return (child/'DATA').resolve(),(child/'CD').resolve()
            except OSError: pass
        return None
    for k in ('zip','save'):
        if cfg.get(k):
            p=Path(cfg[k]).parent; add(p)
            for a in list(p.parents)[:3]: add(a)
    for k in ('candidate','baseline','repo'):
        if old.get(k):
            p=Path(old[k]); add(p if p.is_dir() else p.parent)
    for p in extra: add(p)
    add(Path.home()/'Games'/'Spellcross Reloaded')
    for r in roots:
        for ini in (r/'config.ini',r/'spellcross.ini'):
            if not ini.is_file(): continue
            try:
                cp=configparser.ConfigParser(interpolation=None,strict=False); cp.read(ini,encoding='utf-8-sig')
                d=Path(os.path.expandvars(cp.get('SPELCROS','spell_path',fallback=''))); c=Path(os.path.expandvars(cp.get('SPELCROS','spellcd_path',fallback='')))
                if not d.is_absolute(): d=r/d
                if not c.is_absolute(): c=r/c
                if valid_data(d) and valid_cd(c): return d.resolve(),c.resolve()
            except (OSError,ValueError,configparser.Error): pass
        for base in (r,r/'retail',r/'original',r/'imported',r/'data'):
            for d,c in ((base/'DATA',base/'CD'),(base,base),(base/'DATA',base),(base,base/'CD')):
                if valid_data(d) and valid_cd(c): return d.resolve(),c.resolve()
    return None

def resolve_commit(ref):
    if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._/-]{0,150}',ref) or '..' in ref: raise ValueError('Neplatný Git commit/ref.')
    req=Request(API+'/commits/'+quote(ref,safe=''),headers={'User-Agent':'SpellcrossGoldenReplay/4','Accept':'application/vnd.github+json'})
    with urlopen(req,timeout=30) as f: value=json.load(f)['sha']
    if not re.fullmatch(r'[0-9a-f]{40}',value): raise ValueError('GitHub nevrátil platný commit.')
    return value

def msbuild():
    previous=read_json(OLD).get('msbuild')
    if previous and Path(previous).is_file(): return previous
    vs=Path(os.environ.get('ProgramFiles(x86)',r'C:\Program Files (x86)'))/'Microsoft Visual Studio/Installer/vswhere.exe'
    if vs.is_file():
        p=subprocess.check_output([str(vs),'-latest','-products','*','-requires','Microsoft.VisualStudio.Component.VC.Tools.x86.x64','-find','MSBuild/Current/Bin/MSBuild.exe'],text=True,timeout=30).strip().splitlines()
        if p and Path(p[0]).is_file(): return p[0]
    p=shutil.which('MSBuild.exe') or shutil.which('msbuild')
    if p: return p
    raise ValueError('Není nainstalovaný Visual Studio C++/MSBuild. Kandidáta nelze sestavit.')

def wxroot(old,build):
    candidates=[]
    for s in (old.get('wxroot'),os.environ.get('wxwin'),os.environ.get('SPELLCROSS_WX_ROOT')):
        if s: candidates.append(Path(s))
    for s in (os.environ.get('VCPKG_ROOT'),os.environ.get('VCPKG_INSTALLATION_ROOT'),str(Path.home()/'vcpkg'),str(Path('C:/vcpkg')),str(Path(build).parents[3]/'VC/vcpkg') if len(Path(build).parents)>3 else ''):
        if s: candidates.append(Path(s)/'installed/x64-windows')
    if old.get('repo'):
        r=Path(old['repo']); candidates.extend([r/'vcpkg_installed/x64-windows',r/'vcpkg/installed/x64-windows',r.parent/'vcpkg/installed/x64-windows'])
    for p in candidates:
        if (p/'include/wx/wx.h').is_file() and (p/'lib').is_dir() and any((p/'lib').glob('wx*.lib')): return p.resolve()
    raise ValueError('wxWidgets x64 nebyly nalezeny v dřívějším nastavení, vcpkg ani proměnných prostředí. Je nutná existující vývojová instalace wxWidgets; utilita nemění systémové závislosti.')

def run(cmd,cwd,emit,env=None,timeout=None):
    emit('> '+subprocess.list2cmdline([str(x) for x in cmd])+'\n')
    # Stream output without a GUI interaction. Each process exits before cleanup.
    with subprocess.Popen([str(x) for x in cmd],cwd=cwd,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,encoding='utf-8',errors='replace') as p:
        if timeout:
            try: out,_=p.communicate(timeout=timeout)
            except subprocess.TimeoutExpired:
                p.kill(); out,_=p.communicate(); emit(out); raise ValueError('Proces překročil časový limit.')
            emit(out)
        else:
            for line in p.stdout: emit(line)
        return p.wait()

def require(cmd,cwd,emit,env=None,timeout=None):
    if run(cmd,cwd,emit,env,timeout)!=0: raise ValueError('Příkaz selhal: '+str(cmd[0]))

def checkout(commit,repo,emit):
    if not shutil.which('git'): raise ValueError('Git není v PATH.')
    repo.mkdir()
    for cmd in (['git','init','-q'],['git','config','core.longpaths','true'],['git','remote','add','origin',REPO],['git','fetch','--depth=1','origin',commit],['git','checkout','--detach','FETCH_HEAD']): require(cmd,repo,emit)
    actual=subprocess.check_output(['git','rev-parse','HEAD'],cwd=repo,text=True).strip()
    if actual!=commit: raise ValueError('Stažený commit nesouhlasí.')
    # Game is built alone; the independent editor submodule is not required.
    return repo

def build_candidate(repo,old,emit):
    b=msbuild(); wx=wxroot(old,b); emit('Automaticky zjištěno wxWidgets: '+str(wx)+'\n')
    env=os.environ.copy(); env['PATH']=str(wx/'bin')+os.pathsep+env.get('PATH','')
    cmd=[b,repo/PROJECT,'/m','/t:Rebuild','/p:Configuration=Release','/p:Platform=x64','/p:wxwin='+str(wx)+os.sep,'/p:VcpkgEnabled=true','/p:VcpkgAutoLink=true','/p:VcpkgTriplet=x64-windows','/p:VcpkgApplocalDeps=true','/v:minimal']
    require(cmd,repo,emit,env)
    exe=repo/EXE
    if not exe.is_file() or not has_replay(exe): raise ValueError('Kandidát nebyl sestaven nebo nepodporuje --tactical-replay.')
    # Stage app-local dependencies, rather than letting baseline resolve candidate DLLs from PATH.
    for dll in (wx/'bin').glob('*.dll'):
        if not (exe.parent/dll.name).exists(): shutil.copy2(dll,exe.parent/dll.name)
    return exe

def smoke(exe,tmp,emit):
    p=tmp/('smoke-'+uuid.uuid4().hex[:8]); missing=tmp/'never-existing-save.scsave'
    cmd=[exe,'--tactical-replay',missing,tmp,tmp,tmp,p,'197','10','enhanced']
    rc=run(cmd,exe.parent,emit,timeout=30)
    trace=p/'replay.txt'
    s=trace.read_text(encoding='utf-8',errors='replace') if trace.is_file() else ''
    if rc!=1 or 'error=missing save or resource directory' not in s or 'result=' in s:
        raise ValueError('EXE neprošel kontrolou headless režimu: '+str(exe))

def baseline_archive():
    return HOME/'baseline'/('Spellcross_Golden_Baseline_'+BASELINE[:7]+'.zip')

def runtime_inventory(root):
    return {p.relative_to(root).as_posix():sha(p) for p in sorted(root.rglob('*'))
            if p.is_file() and p.relative_to(root).as_posix()!='symbols/cache-manifest.json'}

def build_identity(old):
    ms=Path(msbuild()); wx=wxroot(old,str(ms))
    # Detect common changes to the build environment; not a full reproducible-build attestation.
    bins={p.name:sha(p) for p in sorted((wx/'bin').glob('*.dll'))}
    libs={p.name:sha(p) for p in sorted((wx/'lib').glob('wx*.lib'))}
    # The default MSVC version used by the VS installation, if available.
    versions={}
    for parent in ms.parents:
        f=parent/'VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt'
        if f.is_file():
            versions['msvc_default']=f.read_text(encoding='utf-8-sig').strip(); break
    return {'msbuild_sha256':sha(ms),'wx_dlls':bins,'wx_libs':libs,**versions}

def verify_cached(root,identity):
    exe,commit,aux=baseline_info(root)
    if commit!=BASELINE: raise ValueError('Cache neobsahuje připnutý baseline commit.')
    m=read_json(exe.parent/'symbols/cache-manifest.json')
    if m.get('commit')!=BASELINE or m.get('files')!=runtime_inventory(exe.parent):
        raise ValueError('Referenční ZIP je neúplný nebo změněný. Neměním jej automaticky: '+str(baseline_archive()))
    if m.get('toolchain')!=identity:
        raise ValueError('Vývojové prostředí se od sestavení baseline změnilo. Pro srovnatelný build obnov původní MSBuild/wxWidgets, nebo vědomě archivuj starý baseline ZIP a vytvoř nový. '+str(baseline_archive()))
    return exe,commit,aux

def publish_baseline(stage,archive):
    # Cache is published atomically only after smoke and integrity checks.
    archive.parent.mkdir(parents=True,exist_ok=True)
    pending=archive.with_name(archive.name+'.'+uuid.uuid4().hex+'.tmp')
    try:
        with zipfile.ZipFile(pending,'x',compression=zipfile.ZIP_DEFLATED,compresslevel=3) as z:
            for f in sorted(stage.rglob('*')):
                if f.is_file(): z.write(f,f.relative_to(stage).as_posix())
        # Never silently replace the established reference, even during concurrent runs.
        try: os.link(pending,archive)
        except FileExistsError: pass
    finally:
        pending.unlink(missing_ok=True)

def prepare_baseline(tmp,old,identity,emit):
    archive=baseline_archive(); dest=tmp/'baseline'
    if not archive.exists():
        emit('První spuštění: sestavuji referenční engine '+BASELINE+'\n')
        repo=checkout(BASELINE,tmp/'baseline-source',emit)
        exe=build_candidate(repo,old,emit)
        stage=tmp/'baseline-package'; stage.mkdir()
        shutil.copy2(exe,stage/'Spellcross.exe')
        for dll in exe.parent.glob('*.dll'): shutil.copy2(dll,stage/dll.name)
        # Use the complete tracked Reloaded auxiliary data, not retail files or optional music.
        shutil.copytree(repo/GAME/'data',stage/'data')
        symbols=stage/'symbols'; symbols.mkdir()
        (symbols/'build-info.txt').write_text('Git commit: '+BASELINE+'\nSpellcross.exe SHA256: '+sha(stage/'Spellcross.exe')+'\n',encoding='utf-8')
        write_json(symbols/'cache-manifest.json',{'commit':BASELINE,'toolchain':identity,'files':runtime_inventory(stage)})
        verify_cached(stage,identity)
        smoke(stage/'Spellcross.exe',tmp,emit)
        publish_baseline(stage,archive)
        emit('Referenční ZIP uložen: '+str(archive)+'\n')
    else: emit('Používám uloženou neměnnou baseline: '+str(archive)+'\n')
    safe_extract(archive,dest)
    return (*verify_cached(dest,identity),archive)

def archive_reports(scratch,target):
    # Copy only text diagnostics; never copy game archives, saves, or builds.
    if not scratch.exists(): return
    for f in scratch.rglob('*'):
        if f.is_file() and not f.is_symlink() and f.name in ('replay.txt','comparison.json'):
            dst=target/f.relative_to(scratch); dst.parent.mkdir(parents=True,exist_ok=True); shutil.copy2(f,dst)


def checked_result(scratch,rc,expected):
    m=read_json(scratch/'comparison.json'); wanted='GOLDEN_MATCH' if expected else 'EQUIVALENCE_MATCH_NOT_GOLDEN'
    return wanted if rc==0 and m.get('status')==wanted and set(m.get('runs',{}))==RUNS else 'FAILED_OR_INCOMPLETE'


def selected_saves(cfg):
    paths=cfg.get('saves') or ([cfg['save']] if cfg.get('save') else [])
    return list(dict.fromkeys(Path(p).expanduser().resolve() for p in paths))


def scenario_name(index,save):
    name=re.sub(r'[^a-zA-Z0-9._-]+','_',save.stem).strip('._')[:70] or 'save'
    return f'{index:03d}-{name}'


def aggregate(states):
    if states and all(x=='GOLDEN_MATCH' for x in states): return 'GOLDEN_MATCH'
    if states and all(x in SUCCESS for x in states): return 'EQUIVALENCE_MATCH_NOT_GOLDEN'
    return 'FAILED_OR_INCOMPLETE'


def write_diffs(target,expected):
    reference=Path(expected) if expected else target/'baseline-a/replay.txt'
    if not reference.is_file(): return
    before=reference.read_text(encoding='utf-8',errors='replace').splitlines(keepends=True)
    with (target/'differences.diff').open('w',encoding='utf-8',newline='') as diff:
        for name in sorted(RUNS):
            trace=target/name/'replay.txt'
            if not trace.is_file(): continue
            after=trace.read_text(encoding='utf-8',errors='replace').splitlines(keepends=True)
            if after!=before:
                diff.writelines(difflib.unified_diff(before,after,fromfile='approved' if expected else 'baseline-a/replay.txt',tofile=name+'/replay.txt'))


def write_summary(out,meta):
    rows=[(s['name'],mode,info) for s in meta['scenarios'] for mode,info in s['modes'].items()]
    counts={state:sum(i['status']==state for _,_,i in rows) for state in ('GOLDEN_MATCH','EQUIVALENCE_MATCH_NOT_GOLDEN','FAILED_OR_INCOMPLETE','NOT_RUN')}
    meta['counts']=counts
    write_json(out/'session.json',meta)
    lines=['Spellcross Golden Replay v4','Status: '+meta['status'],'Baseline: '+meta.get('baseline_commit',BASELINE),'Candidate: '+meta.get('candidate_commit','not resolved'),'Cleanup: '+meta['cleanup'],'','Scenario | Mode | Status | Report']
    for name,mode,info in rows: lines.append(f"{name} | {mode} | {info['status']} | {info['report']}")
    lines.extend(['','Counts: '+json.dumps(counts)])
    if meta.get('error'): lines.append('Error: '+meta['error'])
    if meta.get('cleanup_error'): lines.append('Cleanup error: '+meta['cleanup_error'])
    (out/'summary.txt').write_text('\n'.join(lines)+'\n',encoding='utf-8')


def run_scenario(cfg,repo,base,cand,bcommit,commit,save,retail,aux,temp,out,entry,say,meta):
    for mode,info in entry['modes'].items():
        target=out/info['report']; target.mkdir(parents=True,exist_ok=False)
        scratch=temp/(entry['id']+'-'+mode)
        expected=cfg.get('expected_'+mode,'').strip()
        if expected: expected=str(Path(expected).resolve())
        data,cd=retail
        with (target/'run.log').open('w',encoding='utf-8') as log:
            def report(s): say(s); log.write(s); log.flush()
            report(f"\n=== {entry['name']} — {mode.upper()} — čtyři automatické běhy ===\n")
            state='FAILED_OR_INCOMPLETE'
            try:
                if not save.is_file(): raise ValueError('Save neexistuje: '+str(save))
                cmd=[sys.executable,repo/TESTS/'compare_tactical_replays.py',base,cand,save,data,cd,aux,scratch,'--baseline-commit',bcommit,'--candidate-commit',commit,'--seed','197','--mode',mode]
                if cfg['require_reaction']: cmd.append('--require-reaction')
                if expected: cmd+=['--expected',expected]
                rc=run(cmd,repo,report); info['exit_code']=rc; state=checked_result(scratch,rc,expected)
            except Exception as e:
                info['error']=str(e); report('CHYBA: '+str(e)+'\n')
            finally:
                # Archiving failure must stop cleanup rather than silently lose evidence.
                try: archive_reports(scratch,target)
                except OSError as e: raise ArchiveError(str(e)) from e
                manifest=read_json(target/'comparison.json')
                if manifest.get('error'): info['error']=manifest['error']
                info['runs']=sorted(manifest.get('runs',{})); info['status']=state
                try: write_diffs(target,expected)
                except (OSError,ValueError) as e: report('Diff není dostupný: '+str(e)+'\n')
                report(state+'\n'); write_json(target/'result.json',info)
                write_summary(out,meta)


class ArchiveError(RuntimeError): pass


def execute(cfg,retail,emit,on_root):
    saves=selected_saves(cfg)
    if not saves: raise ValueError('Vyber alespoň jeden taktický save.')
    if len(saves)>1 and any(cfg.get('expected_'+m) for m in ('enhanced','original')):
        raise ValueError('Schválený trace je specifický pro jeden save; při dávce jej odpoj.')
    modes=['enhanced','original'] if cfg['mode']=='both' else [cfg['mode']]
    if any(m not in ('enhanced','original') for m in modes): raise ValueError('Neplatný režim.')
    root=Path(cfg['results_dir']).expanduser().resolve() if cfg.get('results_dir') else HOME/'results'
    # Prevent a custom result path from being erased with the working directory.
    temp_root=Path(tempfile.gettempdir()).resolve(); resolved=root.resolve()
    if cfg.get('results_dir') and (resolved==temp_root or temp_root in resolved.parents): raise ValueError('Výsledky musí být mimo systémový TEMP.')
    out=root/(dt.datetime.now().strftime('%Y%m%d-%H%M%S')+'-'+uuid.uuid4().hex[:8]); out.mkdir(parents=True); on_root(out)
    scenarios=[]
    for index,save in enumerate(saves,1):
        name=scenario_name(index,save)
        scenarios.append({'id':name,'name':save.name,'path':str(save),'modes':{m:{'status':'NOT_RUN','report':name+'/'+m} for m in modes}})
    meta={'status':'FAILED_OR_INCOMPLETE','scenarios':scenarios,'settings':cfg,'seed':197,'cleanup':'pending'}
    write_summary(out,meta); temp=None; preserve=False
    with (out/'session.log').open('w',encoding='utf-8') as log:
        def say(s): emit(s); log.write(s); log.flush()
        try:
            temp=Path(tempfile.mkdtemp(prefix='SpellcrossGoldenReplay-')); say('TEMP: '+str(temp)+'\nVýsledky: '+str(out)+'\n')
            old=read_json(OLD); commit=resolve_commit(cfg['commit']); meta['candidate_commit']=commit; say('Candidate: '+commit+'\n'); write_summary(out,meta)
            if commit==BASELINE: raise ValueError('Candidate je stejný commit jako baseline. Vyber odlišnou verzi.')
            identity=build_identity(old)
            base,bcommit,aux,archive=prepare_baseline(temp,old,identity,say)
            meta.update(baseline_commit=bcommit,baseline_zip_sha256=sha(archive),toolchain=identity); say('Baseline: '+bcommit+'\n'); smoke(base,temp,say); write_summary(out,meta)
            repo=checkout(commit,temp/'source',say)
            for f in ('compare_tactical_replays.py','run_tactical_replay.py'):
                if not (repo/TESTS/f).is_file(): raise ValueError('Candidate nemá potřebný runner: '+f)
            meta['runner_sha256']={f:sha(repo/TESTS/f) for f in ('compare_tactical_replays.py','run_tactical_replay.py')}; write_summary(out,meta)
            cand=build_candidate(repo,old,say); smoke(cand,temp,say)
            if build_identity(old)!=identity: raise ValueError('Vývojové prostředí se během testu změnilo.')
            for save,entry in zip(saves,scenarios):
                try: entry['save_sha256']=sha(save)
                except OSError as e: entry['save_error']=str(e)
                run_scenario(cfg,repo,base,cand,bcommit,commit,save,retail,aux,temp,out,entry,say,meta)
            meta['status']=aggregate([i['status'] for s in scenarios for i in s['modes'].values()])
        except ArchiveError as e:
            preserve=True; meta['error']='Archivace selhala: '+str(e); say('\n'+meta['error']+'\n')
        except Exception as e: meta['error']=str(e); say('\nCHYBA: '+str(e)+'\n')
        finally:
            if temp and preserve:
                meta['cleanup']='preserved_for_recovery'; meta['temporary_path']=str(temp); say('TEMP zachován kvůli neúspěšné archivaci: '+str(temp)+'\n')
            elif temp:
                try:
                    def writable(func,path,exc): os.chmod(path,stat.S_IWRITE|stat.S_IREAD); func(path)
                    shutil.rmtree(temp,onerror=writable); meta['cleanup']='done'; say('TEMP uklizen.\n')
                except OSError as e: meta['cleanup']='failed'; meta['cleanup_error']=str(e); meta['temporary_path']=str(temp); say('Úklid selhal: '+str(temp)+' — '+str(e)+'\n')
            else: meta['cleanup']='not_created'
            write_summary(out,meta)
            say('Souhrn: '+str(out/'summary.txt')+'\n'+meta['status']+' '+str(meta['counts'])+'\n')
    return meta['status'] if meta['cleanup'] in ('done','not_created') else meta['status']+' / TEMP NEUKLIZEN'

class App:
    def __init__(self,root):
        self.root=root; root.title(APP); root.geometry('900x600'); self.q=queue.Queue(); self.busy=False; self.last=None; self.cfg=load_cfg()
        self.saves=list(self.cfg['saves']); self.vars={k:(tk.BooleanVar(value=v) if isinstance(v,bool) else tk.StringVar(value=v)) for k,v in self.cfg.items() if k!='saves'}
        self.save_label=tk.StringVar(); self.update_save_label()
        f=ttk.Frame(root,padding=14); f.pack(fill='both',expand=True); f.columnconfigure(1,weight=1); f.rowconfigure(6,weight=1)
        ttk.Label(f,text=APP,font=('Segoe UI',18,'bold')).grid(row=0,column=0,columnspan=3,sticky='w',pady=(0,12))
        ttk.Label(f,text='Baseline commit').grid(row=1,column=0,sticky='w',padx=(0,8),pady=4)
        ttk.Label(f,text=BASELINE[:7]+' — automaticky sestavená a uložená reference').grid(row=1,column=1,columnspan=2,sticky='w',pady=4)
        ttk.Label(f,text='Candidate commit').grid(row=2,column=0,sticky='w',padx=(0,8),pady=4)
        ttk.Entry(f,textvariable=self.vars['commit']).grid(row=2,column=1,columnspan=2,sticky='ew',pady=4)
        ttk.Label(f,text='Taktické savy').grid(row=3,column=0,sticky='w',padx=(0,8),pady=4)
        ttk.Entry(f,textvariable=self.save_label,state='readonly').grid(row=3,column=1,sticky='ew',pady=4)
        pickers=ttk.Frame(f); pickers.grid(row=3,column=2,padx=5)
        ttk.Button(pickers,text='Savy…',command=self.pick).pack(side='left')
        ttk.Button(pickers,text='Složka…',command=self.pick_folder).pack(side='left',padx=4)
        bar=ttk.Frame(f); bar.grid(row=4,column=0,columnspan=3,sticky='ew',pady=8)
        self.btn=ttk.Button(bar,text='RUN',command=self.start); self.btn.pack(side='left'); ttk.Button(bar,text='Výsledky',command=self.open_results).pack(side='left',padx=6); ttk.Button(bar,text='Volby',command=self.options).pack(side='left')
        self.status=ttk.Label(f,text='Připraveno — během testu se hra ručně neovládá.'); self.status.grid(row=5,column=0,columnspan=3,sticky='w')
        self.log=ScrolledText(f,wrap='word',font=('Consolas',10),state='disabled'); self.log.grid(row=6,column=0,columnspan=3,sticky='nsew',pady=(8,0)); root.after(100,self.poll); root.protocol('WM_DELETE_WINDOW',self.close)
    def update_save_label(self):
        self.save_label.set(f"{len(self.saves)} souborů: "+', '.join(Path(x).name for x in self.saves) if self.saves else 'Vyber jeden nebo více savů')
    def pick(self):
        if self.busy:return
        paths=filedialog.askopenfilenames(filetypes=[('Taktické savy','*.scsave'),('Vše','*')]);
        if paths:self.saves=list(paths); self.update_save_label()
    def pick_folder(self):
        if self.busy:return
        folder=filedialog.askdirectory()
        if folder:
            paths=sorted(str(p) for p in Path(folder).iterdir() if p.is_file() and p.suffix.lower()=='.scsave')
            if not paths:messagebox.showerror(APP,'Složka neobsahuje žádné .scsave.'); return
            self.saves=paths; self.update_save_label()
    def config(self):
        c={k:v.get() for k,v in self.vars.items()}; c['saves']=list(self.saves); c['save']=self.saves[0] if self.saves else ''; return c
    def options(self):
        if self.busy:return
        w=tk.Toplevel(self.root); w.title('Volitelné nastavení'); w.transient(self.root); w.grab_set()
        ttk.Label(w,text='Režim').pack(anchor='w',padx=10,pady=4); ttk.Combobox(w,textvariable=self.vars['mode'],values=('enhanced','original','both'),state='readonly').pack(fill='x',padx=10)
        ttk.Checkbutton(w,text='Vyžadovat zahájenou reakční palbu',variable=self.vars['require_reaction']).pack(anchor='w',padx=10,pady=4)
        for k,l in [('expected_enhanced','Schválený trace Enhanced'),('expected_original','Schválený trace Original'),('retail_root','Originální data (pouze při změně)'),('results_dir','Složka výsledků (prázdná = výchozí)')]:
            ttk.Label(w,text=l).pack(anchor='w',padx=10); r=ttk.Frame(w); r.pack(fill='x',padx=10,pady=4); ttk.Entry(r,textvariable=self.vars[k],width=55).pack(side='left',fill='x',expand=True)
            def choose(key=k):
                p=filedialog.askdirectory(parent=w) if key in ('retail_root','results_dir') else filedialog.askopenfilename(parent=w)
                if p:self.vars[key].set(p)
            ttk.Button(r,text='…',command=choose).pack(side='left')
        ttk.Button(w,text='OK',command=w.destroy).pack(pady=8)
    def start(self):
        if self.busy:return
        c=self.config()
        saves=selected_saves(c)
        if not saves or not all(p.is_file() for p in saves) or not c['commit'].strip(): messagebox.showerror(APP,'Vyber commit kandidáta a existující taktické savy.'); return
        if len(saves)>1 and any(c[k] for k in ('expected_enhanced','expected_original')): messagebox.showerror(APP,'Schválený trace je pro jeden save. Pro dávku jej odpoj ve Volbách.'); return
        if c['mode'] not in ('enhanced','original','both'): messagebox.showerror(APP,'Neplatný režim.'); return
        for k in ('expected_enhanced','expected_original'):
            if c[k] and not Path(c[k]).is_file(): messagebox.showerror(APP,'Schválený trace neexistuje: '+c[k]); return
        retail=discover_retail(c,read_json(OLD))
        if not retail:
            messagebox.showinfo(APP,'Originální data nejsou v release ZIPu a nepodařilo se je najít. Jednorázově vyber složku s originálními DATA a CD (INFO.FS).')
            p=filedialog.askdirectory();
            if not p:return
            c['retail_root']=p; self.vars['retail_root'].set(p); retail=discover_retail(c,read_json(OLD))
            if not retail: messagebox.showerror(APP,'V této složce nebyla nalezena úplná dvojice DATA/CD.'); return
        write_json(SETTINGS,c); self.busy=True; self.btn.config(state='disabled'); self.status.config(text='Probíhá automatický test…'); self.log.config(state='normal'); self.log.delete('1.0','end'); self.log.config(state='disabled')
        def work():
            try: result=execute(c,retail,lambda s:self.q.put(('log',s)),lambda p:self.q.put(('root',p)))
            except Exception as e: self.q.put(('log',str(e)+'\n')); result='FAILED_OR_INCOMPLETE'
            self.q.put(('done',result))
        threading.Thread(target=work,daemon=False).start()
    def poll(self):
        try:
            for _ in range(250):
                k,v=self.q.get_nowait()
                if k=='log': self.log.config(state='normal'); self.log.insert('end',v); self.log.see('end'); self.log.config(state='disabled')
                elif k=='root': self.last=v
                else: self.busy=False; self.btn.config(state='normal'); self.status.config(text=v)
        except queue.Empty:pass
        self.root.after(100,self.poll)
    def open_results(self):
        p=self.last or (Path(self.vars['results_dir'].get()).expanduser() if self.vars['results_dir'].get() else HOME/'results'); p.mkdir(parents=True,exist_ok=True); os.startfile(str(p))
    def close(self):
        if self.busy: messagebox.showinfo(APP,'Nejdříve nech test dokončit, aby mohl bezpečně uklidit TEMP.'); return
        write_json(SETTINGS,self.config()); self.root.destroy()

if __name__=='__main__':
    root=tk.Tk(); App(root); root.mainloop()
