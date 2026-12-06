#!/usr/bin/env python3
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

"""Minimal Spellcross FS/QH/LST inventory extractor.
Reads FS index and exports QH x,y,w,h records and LST references. LZ decompression is intentionally not embedded; use the project's LZ decoder for decoded sizes.
"""
from pathlib import Path
import struct,re,csv,sys

def fs_entries(path):
 b=Path(path).read_bytes(); n=struct.unpack_from("<I",b,0)[0]; p=4
 for i in range(n):
  name=b[p:p+13].split(b"\0",1)[0].decode("latin1"); p+=13
  off,size=struct.unpack_from("<II",b,p);p+=8
  yield name,off,size,b[off:off+size]

def qh_records(data):
 lines=data.decode("latin1").replace("\r\n","\n").replace("\r","\n").split("\n")
 rx=re.compile(r"^\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*$")
 i=0
 while i<len(lines):
  m=rx.match(lines[i]); i+=1
  if not m: continue
  x,y,w,h=map(int,m.groups()); desc=[]
  while i<len(lines) and not rx.match(lines[i]) and not lines[i].lstrip().startswith(";"):
   if lines[i].strip(): desc.append(lines[i].strip())
   i+=1
  yield x,y,w,h," ".join(desc)

if __name__=="__main__":
 if len(sys.argv)<2: raise SystemExit("usage: extract_spellcross_layout.py COMMON.FS [INFO.FS]")
 for fs in sys.argv[1:]:
  for name,off,size,data in fs_entries(fs):
   if name.upper().endswith(".QH"):
    for n,(x,y,w,h,d) in enumerate(qh_records(data),1): print(f"QH,{Path(fs).name},{name},{n},{x},{y},{w},{h},{d}")
   elif name.upper().endswith(".LST"):
    for n,s in enumerate(data.decode("latin1").splitlines(),1):
     if s.strip(): print(f"LST,{Path(fs).name},{name},{n},{s.strip()}")
