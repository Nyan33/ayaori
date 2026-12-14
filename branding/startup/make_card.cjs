// SPDX-License-Identifier: GPL-3.0-only
// Artwork authoring only: this script is not run by the Studio.
const {createCanvas:layer}=require('@napi-rs/canvas');
const {writeFileSync}=require('node:fs');
const W=1440,H=810;
 function grad(x,y,u,v,stops){const g=ctx.createLinearGradient(x,y,u,v);for(const [p,col] of stops)g.addColorStop(p,col);return g}
 function glow(x,y,r,stops){const g=ctx.createRadialGradient(x,y,0,x,y,r);for(const [p,col] of stops)g.addColorStop(p,col);ctx.fillStyle=g;ctx.fillRect(x-r,y-r,2*r,2*r)}
 function surface(x,y,w,h,r,fill){ctx.beginPath();ctx.roundRect(x,y,w,h,r);ctx.fillStyle=fill;ctx.fill()}
 const metal=layer(W,H);const ctx=metal.getContext('2d');
 let seed=127;
 const rand=()=>{seed=(1664525*seed+1013904223)>>>0;return seed/4294967296};
 ctx.fillStyle='#0c0e11';ctx.fillRect(0,0,W,H);
 glow(270,100,1150,[[0,'#262b31'],[1,'#0c0e11']]);
 ctx.save();ctx.shadowColor='#030306ec';ctx.shadowBlur=42;ctx.shadowOffsetY=17;surface(45,43,1350,724,26,'#000');ctx.restore();
 surface(45,43,1350,724,26,grad(0,43,0,767,[[0,'#9b9ba0'],[.01,'#565965'],[.2,'#30353a'],[.9,'#292a30'],[1,'#06070a']]));
 surface(47,45,1346,718,24,'#0e1114');
 surface(50,48,1340,712,21,grad(80,48,1150,815,[[0,'#373f47'],[.3,'#222932'],[.58,'#191e25'],[1,'#14171b']]));
 ctx.save();ctx.clip();
 glow(365,320,530,[[0,'#7c879953'],[.6,'#4e586121'],[1,'#41485700']]);
 glow(1360,0,620,[[0,'#686d7833'],[1,'#21232a00']]);
 const grain=ctx.getImageData(0,0,W,H);
 for(let y=0;y<H;y++){
   let streak=0;for(let x=0;x<W;x++){
     let i=4*(y*W+x);streak=.968*streak+(.5-rand())*.82;
     let value=(rand()+rand()-1)*6.8+streak;
     for(let k=0;k<3;k++)grain.data[i+k]+=value;
   }
 }
 ctx.putImageData(grain,0,0);
 const thread1=grad(50,0,900,0,[[0,'#8395ac55'],[.27,'#bdd4ea65'],[.52,'#8291a53e'],[.76,'#b2bfd81b'],[1,'#abb8c500']]);
 const thread2=grad(50,0,1060,0,[[0,'#dc9c6a9a'],[.22,'#daa36581'],[.45,'#ff994a4f'],[.74,'#df9f653a'],[1,'#dc754a00']]);
 function ribbon(points,n,col,weight){
    for(let i=0;i<n;i++){
      const u=i/(n-1);let p=points.map(a=>a[0]+u*(a[1]-a[0]));ctx.beginPath();ctx.moveTo(p[0],p[1]);for(let k=2;k<p.length;k+=6)ctx.bezierCurveTo(...p.slice(k,k+6));ctx.strokeStyle=col;ctx.lineWidth=weight;ctx.stroke()
    }
 }
 ribbon([[0,0],[210,520],[285,270],[611,30],[371,356],[56,490],[567,602],[184,337],[756,788],[309,199],[770,795],[4,105],[1000,985],[12,198]],38,thread1,.97);
 ribbon([[0,0],[511,412],[235,233],[445,475],[315,335],[132,168],[530,537],[426,395],[702,716],[655,622],[872,901],[453,643],[1134,1160],[570,532]],21,thread2,1.08);
 ctx.restore();
writeFileSync(process.argv[2] || 'card.png',metal.toBuffer('image/png'));
