#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read only a scoped AyaoriKeys log. Never connect to a device or change it.
Separate app-reported PCM and Android output progress from air/speaker latency."""
import argparse
import json
import math
import re
from pathlib import Path
from pack import CRITICAL

def require(ok,message):
    if not ok:
        raise ValueError(message)

def number(row,field):
    raw=row[field]
    require(raw.isdigit(), 'invalid '+field)
    return int(raw)

def level(row,field):
    value=float(row[field])
    require(math.isfinite(value) and 0<=value<=1.5,'invalid amplitude '+field)
    return value

def rows(text):
    for line in text.splitlines():
        hit=re.search(r'\b(KEYS_[A-Z_]+)\b(.*)',line)
        if hit:
            fields=dict(pair.split('=',1) for pair in hit[2].split() if '=' in pair)
            yield hit[1],fields,hit[2].strip()

def sessions(text):
    current=[]
    for row in rows(text):
        if row[0]=='KEYS_APP' and current:
            yield current
            current=[]
        if row[0]=='KEYS_APP' or current:
            current.append(row)
    if current:
        yield current

def audit(session,expected_worker,pitches=(60,67)):
    def allof(tag):
        return [fields for name,fields,_ in session if name=='KEYS_'+tag]
    def only(tag):
        found=allof(tag)
        require(len(found)==1, 'expected one KEYS_'+tag)
        return found[0]
    require(not allof('FAILED') and not allof('ERROR'),'session error')
    app=only('APP')
    uid=number(app,'uid')
    require(10000<=uid%100000<20000 and app['target']=='35' and app['cap']=='0' and
            app['native']=='readonly','bad app credentials')
    for tag in ('LAUNCHER','BOX'):
        found=allof(tag)
        require(found and all(f==found[0] for f in found), 'changed or absent '+tag)
        require(number(found[0],'uid')==uid and found[0]['cap']=='0' and number(found[0],'pid')>0,
                'child credentials')
    require(allof('LAUNCHER')[0]['context'].startswith('u:r:untrusted_app:s0:'),'app SELinux context')
    worker_pid=number(allof('BOX')[0],'pid')
    processor=allof('PROCESSOR')
    require(processor and all(p=={'name':'Dexed','id':'ABCDEF019182FAEB4447534244657864',
                                  'version':'1.1.1'} for p in processor),'wrong processor')
    hashes={}
    for name,_,raw in session:
        if name=='KEYS_FILE':
            digest,path=raw.split(None,1)
            require(path not in hashes,'duplicate digest')
            hashes[path]=digest
    require(hashes=={**CRITICAL,'work/keys.exe':expected_worker},'fixture digest mismatch')
    output=only('OUTPUT')
    require((number(output,'rate'),number(output,'block'),number(output,'channels'))==(48000,256,2)
            and number(output,'buffer')>0,'wrong AudioTrack format')
    ready=only('READY')
    previous_head=number(ready,'played')
    require(previous_head>=1024 and number(ready,'route')>0,'not playing')
    require(any(number(rect,'width')>0 and number(rect,'height')>0 and rect['base']=='60'
                for rect in allof('RECT')),'missing playable keyboard')
    touches=allof('TOUCH')
    acks=allof('ACK')
    edges=[(key,on) for key in pitches for on in (True,False)]
    require(len(touches)==len(acks)==len(edges),'unexpected number of presses')
    measurements=allof('PCM')
    peaks=[]
    previous_seq=number(ready,'seq')
    prev_time=-1
    for touch,ack,(pitch,on) in zip(touches,acks,edges):
        require(touch['accepted']=='true' and all(touch[k]==ack[k] for k in
                ('key','pointer','velocity','eventUs')),'orphan or refused event')
        require(number(ack,'key')==pitch and (number(ack,'velocity')>0)==on,'wrong edge')
        require(prev_time<number(ack,'eventUs')<=number(ack,'replyUs'),'invalid event timing')
        prev_time=number(ack,'eventUs')
        seq=number(ack,'seq')
        require(seq>previous_seq and number(ack,'played')>previous_head,'stalled or reordered event')
        matching=[p for p in measurements if number(p,'first')==seq+(4 if on else 36)]
        require(len(matching)==1,'no independent PCM window for '+str(seq))
        pcm=matching[0]
        require(number(pcm,'frames')==4096 and number(pcm,'voices')==int(on) and
                number(pcm,'played')>number(ack,'played'),'stalled PCM')
        c,g,peak=(level(pcm,k) for k in ('C4','G4','peak'))
        if on:
            note,other=(c,g) if pitch==60 else (g,c)
            require(note>.03 and other<.02 and note>4*other and peak<1,'absent, clipped or wrong note')
        else:
            require(max(c,g,peak)<1e-5,'held note after release')
        ahead=(seq+1)*256-number(ack,'played')
        require(0<=ahead<=number(output,'buffer')+256,'inconsistent output progress')
        peaks.append(dict(key=pitch,on=on,C4=c,G4=g,peak=peak,seq=seq,played=number(pcm,'played'),
                          reply_us=number(ack,'replyUs')-number(ack,'eventUs'),
                          queued_frames_after_write=ahead))
        previous_head=number(pcm,'played')
        previous_seq=seq
    end=only('END')
    require(number(end,'events')==len(edges) and number(end,'played')>=previous_head and
            number(end,'route')==number(ready,'route'),'event count or output route changed')
    require(only('CLOSED')['status']=='0' and only('EXIT')=={'pid':str(worker_pid),'status':'0'}
            and len(allof('CLOSE_OK'))==1,'unclean worker exit')
    return {'packets':number(end,'packets'),'worker_pid':worker_pid,'uid':uid,'route':number(end,'route'),
            'buffer_frames':number(output,'buffer'),'underruns':number(end,'underruns'),
            'volume_step':number(output,'volume'),'played_frames':number(end,'played'),
            'pcm_windows':peaks}

def pair(selected,expected_worker):
    require(len(selected)==2,'expected two sessions')
    first=audit(selected[0],expected_worker)
    second=audit(selected[1],expected_worker,(60,))
    for current,cached in zip(selected,['false','true']):
        require([fields for name,fields,_ in current if name=='KEYS_FIXTURE']==[{'cached':cached}],
                'unexpected cache state')
    require(first['worker_pid']!=second['worker_pid'] and first['uid']==second['uid'],
            'expected a fresh worker in the same app')
    require(first['route']==second['route'],'output route changed after restart')
    return {'cold':first,'restart':second}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log',type=Path)
    parser.add_argument('--worker-sha256',required=True)
    parser.add_argument('--session',type=int,default=0)
    parser.add_argument('--with-restart',action='store_true')
    args=parser.parse_args()
    require(re.fullmatch('[0-9a-f]{64}',args.worker_sha256),'invalid worker SHA-256')
    log=args.log.read_text(encoding='utf-8-sig')
    selected=list(sessions(log))
    require(0<=args.session<len(selected),'requested session absent')
    result=(pair(selected,args.worker_sha256) if args.with_restart else
            audit(selected[args.session],args.worker_sha256))
    print(json.dumps(result,indent=2))

if __name__=='__main__':
    main()
