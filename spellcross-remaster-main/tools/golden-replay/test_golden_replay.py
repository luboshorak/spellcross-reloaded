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

import json, tempfile, unittest, zipfile
from pathlib import Path
from unittest.mock import patch
import golden_replay as g

class Tests(unittest.TestCase):
    def test_zip_and_provenance(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); z=p/'base.zip'; b=b'MZ--tactical-replay'; import hashlib
            with zipfile.ZipFile(z,'w') as f:
                f.writestr('Spellcross.exe',b); f.writestr('symbols/build-info.txt','Git commit: '+'a'*40+'\nSpellcross.exe SHA256: '+hashlib.sha256(b).hexdigest()+'\n'); f.writestr('data/units.fsa',b'x')
            g.safe_extract(z,p/'base'); exe,commit,aux=g.baseline_info(p/'base'); self.assertEqual(commit,'a'*40); self.assertEqual(exe.read_bytes(),b); self.assertEqual(aux.name,'data')
            exe.write_bytes(b'wrong'); self.assertRaises(ValueError,g.baseline_info,p/'base')
    def test_zip_traversal(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); z=p/'bad.zip'
            with zipfile.ZipFile(z,'w') as f:f.writestr('../evil.txt','x')
            self.assertRaises(ValueError,g.safe_extract,z,p/'base'); self.assertFalse((p/'evil.txt').exists())
    def test_legacy_config_reuse(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); data=p/'DATA'; cd=p/'CD'; data.mkdir(); cd.mkdir()
            for f in g.DATA_FILES:(data/f).touch()
            (cd/'INFO.FS').touch(); self.assertEqual(g.discover_retail(g.DEFAULT,{'data':str(data),'cd':str(cd)}),(data,cd))
    def test_status_not_golden(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); g.write_json(p/'comparison.json',{'status':'EQUIVALENCE_MATCH_NOT_GOLDEN','runs':{k:{} for k in g.RUNS}})
            self.assertEqual(g.checked_result(p,0,''),'EQUIVALENCE_MATCH_NOT_GOLDEN'); self.assertEqual(g.checked_result(p,0,'approved.txt'),'FAILED_OR_INCOMPLETE'); self.assertEqual(g.checked_result(p,1,''),'FAILED_OR_INCOMPLETE')
    def test_cleanup_on_failure(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); t=p/'temp'; t.mkdir(); (t/'sentinel').write_text('x'); home=p/'persist'; results=[]
            with patch.object(g,'HOME',home),patch.object(g.tempfile,'mkdtemp',return_value=str(t)),patch.object(g,'resolve_commit',return_value='b'*40),patch.object(g,'build_identity',return_value={}),patch.object(g,'prepare_baseline',side_effect=ValueError('broken zip')):
                state=g.execute(dict(g.DEFAULT,save=str(p/'fixture.scsave')),(p,p),lambda _:None,results.append)
            self.assertEqual(state,'FAILED_OR_INCOMPLETE'); self.assertFalse(t.exists()); m=g.read_json(results[0]/'session.json'); self.assertEqual(m['cleanup'],'done'); self.assertEqual(m['error'],'broken zip')
    def test_full_mock_pipeline(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); t=p/'temp'; t.mkdir(); home=p/'persist'; archive=p/'release.zip'; archive.touch(); save=p/'test.scsave'; save.touch(); repo=t/'source'; (repo/g.TESTS).mkdir(parents=True)
            for f in ('compare_tactical_replays.py','run_tactical_replay.py'):(repo/g.TESTS/f).touch()
            results=[]; cfg=dict(g.DEFAULT,zip=str(archive),save=str(save),mode='both')
            def run(cmd,cwd,emit,env=None,timeout=None):
                scratch=Path(cmd[8]); scratch.mkdir(); g.write_json(scratch/'comparison.json',{'status':'EQUIVALENCE_MATCH_NOT_GOLDEN','runs':{k:{} for k in g.RUNS}}); (scratch/'baseline-a').mkdir(); (scratch/'baseline-a'/'replay.txt').write_text('trace'); (scratch/'large.tmp').write_text('not retained'); return 0
            with patch.object(g,'HOME',home),patch.object(g.tempfile,'mkdtemp',return_value=str(t)),patch.object(g,'build_identity',return_value={}),patch.object(g,'prepare_baseline',return_value=(t/'baseline.exe',g.BASELINE,t/'data',archive)),patch.object(g,'smoke'),patch.object(g,'resolve_commit',return_value='b'*40),patch.object(g,'checkout',return_value=repo),patch.object(g,'build_candidate',return_value=t/'candidate.exe'),patch.object(g,'run',side_effect=run):
                state=g.execute(cfg,(p,p),lambda _:None,results.append)
            self.assertEqual(state,'EQUIVALENCE_MATCH_NOT_GOLDEN'); self.assertFalse(t.exists()); self.assertTrue((results[0]/'001-test/enhanced/baseline-a/replay.txt').is_file()); self.assertTrue((results[0]/'001-test/original/comparison.json').is_file()); self.assertFalse((results[0]/'001-test/enhanced/large.tmp').exists())
    def test_build_cache_once_and_detect_tampering(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); home=p/'persist'; temp1=p/'temp1'; temp1.mkdir(); temp2=p/'temp2'; temp2.mkdir(); temp3=p/'temp3'; temp3.mkdir()
            def fake_checkout(commit,repo,emit):
                self.assertEqual(commit,g.BASELINE); (repo/g.GAME/'data').mkdir(parents=True); (repo/g.GAME/'data/units.fsa').write_bytes(b'aux'); return repo
            def fake_build(repo,old,emit):
                exe=repo/g.EXE; exe.parent.mkdir(parents=True); exe.write_bytes(b'MZ--tactical-replay'); (exe.parent/'wx.dll').write_bytes(b'dll'); return exe
            with patch.object(g,'HOME',home),patch.object(g,'checkout',side_effect=fake_checkout) as checkout,patch.object(g,'build_candidate',side_effect=fake_build) as build,patch.object(g,'smoke'):
                exe,commit,aux,archive=g.prepare_baseline(temp1,{}, {'toolchain':'A'},lambda _:None)
                original=g.sha(archive); self.assertEqual(commit,g.BASELINE); self.assertTrue(exe.exists()); self.assertTrue((aux/'units.fsa').is_file())
                shutil=__import__('shutil'); shutil.rmtree(temp1)
                g.prepare_baseline(temp2,{}, {'toolchain':'A'},lambda _:None)
                self.assertEqual(checkout.call_count,1); self.assertEqual(build.call_count,1); self.assertEqual(g.sha(archive),original)
                with self.assertRaisesRegex(ValueError,'Vývojové prostředí'): g.prepare_baseline(temp3,{}, {'toolchain':'B'},lambda _:None)
                (temp2/'baseline/wx.dll').write_bytes(b'corrupted')
                with self.assertRaisesRegex(ValueError,'neúplný nebo změněný'):g.verify_cached(temp2/'baseline',{'toolchain':'A'})
    def test_failed_baseline_not_published(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); t=p/'temp'; t.mkdir(); home=p/'persist'
            with patch.object(g,'HOME',home),patch.object(g,'checkout',side_effect=ValueError('build unavailable')):
                with self.assertRaises(ValueError):g.prepare_baseline(t,{}, {},lambda _:None)
                self.assertFalse(g.baseline_archive().exists())
    def test_first_build_smoke_failure_not_published(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); t=p/'temp'; t.mkdir(); home=p/'persist'; repo=t/'baseline-source'; data=repo/g.GAME/'data'; data.mkdir(parents=True); (data/'units.fsa').touch(); exe=repo/g.EXE; exe.parent.mkdir(parents=True); exe.write_bytes(b'MZ--tactical-replay')
            with patch.object(g,'HOME',home),patch.object(g,'checkout',return_value=repo),patch.object(g,'build_candidate',return_value=exe),patch.object(g,'smoke',side_effect=ValueError('smoke failed')):
                with self.assertRaisesRegex(ValueError,'smoke failed'):g.prepare_baseline(t,{}, {},lambda _:None)
                self.assertFalse(g.baseline_archive().exists())
    def test_batch_continues_and_preserves_partial_trace(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); t=p/'temp'; t.mkdir(); home=p/'persist'; archive=p/'release.zip'; archive.touch(); repo=t/'source'; (repo/g.TESTS).mkdir(parents=True)
            for f in ('compare_tactical_replays.py','run_tactical_replay.py'):(repo/g.TESTS/f).touch()
            a=p/'a'; b=p/'b'; a.mkdir(); b.mkdir(); saves=[a/'same.scsave',b/'same.scsave']
            for save in saves: save.write_bytes(b'fixture')
            cfg=dict(g.DEFAULT,saves=[str(s) for s in saves],mode='both'); results=[]; calls=[]
            def run(cmd,cwd,emit,env=None,timeout=None):
                scratch=Path(cmd[8]); calls.append(scratch); scratch.mkdir(); fail=len(calls)==1
                for name in (['baseline-a','candidate-a'] if fail else sorted(g.RUNS)):
                    dest=scratch/name; dest.mkdir(); (dest/'replay.txt').write_text('different\n' if fail and name=='candidate-a' else 'trace\n')
                g.write_json(scratch/'comparison.json',{'status':'FAILED_OR_INCOMPLETE' if fail else 'EQUIVALENCE_MATCH_NOT_GOLDEN','runs':{'baseline-a':{}} if fail else {k:{} for k in g.RUNS},**({'error':'mismatch'} if fail else {})}); (scratch/'game-data.fs').write_bytes(b'not retained'); emit('comparison output\n'); return int(fail)
            with patch.object(g,'HOME',home),patch.object(g.tempfile,'mkdtemp',return_value=str(t)),patch.object(g,'build_identity',return_value={}),patch.object(g,'prepare_baseline',return_value=(t/'baseline.exe',g.BASELINE,t/'data',archive)) as baseline,patch.object(g,'smoke'),patch.object(g,'resolve_commit',return_value='b'*40),patch.object(g,'checkout',return_value=repo),patch.object(g,'build_candidate',return_value=t/'candidate.exe') as build,patch.object(g,'run',side_effect=run):
                state=g.execute(cfg,(p,p),lambda _:None,results.append)
            self.assertEqual(state,'FAILED_OR_INCOMPLETE'); self.assertEqual(len(set(calls)),4); self.assertEqual(build.call_count,1); self.assertEqual(baseline.call_count,1); self.assertFalse(t.exists()); out=results[0]
            self.assertIn('+different',(out/'001-same/enhanced/differences.diff').read_text()); self.assertTrue((out/'001-same/enhanced/candidate-a/replay.txt').is_file()); self.assertTrue((out/'002-same/original/candidate-b/replay.txt').is_file()); self.assertFalse(list(out.rglob('*.fs'))); self.assertFalse(list(out.rglob('*.scsave')))
            self.assertEqual(g.read_json(out/'session.json')['counts'],{'GOLDEN_MATCH':0,'EQUIVALENCE_MATCH_NOT_GOLDEN':3,'FAILED_OR_INCOMPLETE':1,'NOT_RUN':0}); self.assertIn('FAILED_OR_INCOMPLETE',(out/'summary.txt').read_text()); self.assertIn('comparison output',(out/'002-same/original/run.log').read_text())
    def test_batch_rejects_single_save_oracle(self):
        cfg=dict(g.DEFAULT,saves=['a.scsave','b.scsave'],expected_original='expected.txt')
        with self.assertRaisesRegex(ValueError,'specifický'):g.execute(cfg,(Path('.'),Path('.')),lambda _:None,lambda _:None)
    def test_deduplicate_and_migration(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); v3=p/'v3.json'; settings=p/'v4.json'; g.write_json(v3,{'save':'a.scsave','mode':'original','require_reaction':True})
            with patch.object(g,'OLD',p/'old'),patch.object(g,'V2',p/'v2'),patch.object(g,'V3',v3),patch.object(g,'SETTINGS',settings):
                c=g.load_cfg(); self.assertEqual(c['saves'],['a.scsave']); self.assertFalse(c['require_reaction']); self.assertEqual(c['mode'],'original')
                g.write_json(settings,dict(c,saves=['a.scsave','a.scsave'],require_reaction=True)); c=g.load_cfg(); self.assertTrue(c['require_reaction']); self.assertEqual(len(g.selected_saves(c)),1)
    def test_archive_failure_preserves_working_files(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d); t=p/'temp'; t.mkdir(); home=p/'persist'; archive=p/'release.zip'; archive.touch(); repo=t/'source'; (repo/g.TESTS).mkdir(parents=True)
            for f in ('compare_tactical_replays.py','run_tactical_replay.py'):(repo/g.TESTS/f).touch()
            save=p/'test.scsave'; save.touch(); results=[]
            with patch.object(g,'HOME',home),patch.object(g.tempfile,'mkdtemp',return_value=str(t)),patch.object(g,'build_identity',return_value={}),patch.object(g,'prepare_baseline',return_value=(t/'baseline.exe',g.BASELINE,t/'data',archive)),patch.object(g,'smoke'),patch.object(g,'resolve_commit',return_value='b'*40),patch.object(g,'checkout',return_value=repo),patch.object(g,'build_candidate',return_value=t/'candidate.exe'),patch.object(g,'run',return_value=1),patch.object(g,'archive_reports',side_effect=OSError('disk full')):
                state=g.execute(dict(g.DEFAULT,save=str(save),mode='original'),(p,p),lambda _:None,results.append)
            self.assertIn('TEMP NEUKLIZEN',state); self.assertTrue(t.exists()); self.assertEqual(g.read_json(results[0]/'session.json')['cleanup'],'preserved_for_recovery')
if __name__=='__main__':unittest.main()
