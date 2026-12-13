#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Build preview.html: an interactive, browser-playable mirror of main.c.
Reuses the exact 5x7 font data from source/font5x7.h so the preview matches
the Switch build. Run:  python tools/build_preview.py
"""
import os, re, json

HERE = os.path.dirname(os.path.abspath(__file__))
HDR = os.path.normpath(os.path.join(HERE, "..", "source", "font5x7.h"))
OUT = os.path.normpath(os.path.join(HERE, "..", "preview.html"))


def load_font():
    text = open(HDR, encoding="utf-8").read()
    glyphs = {}
    for m in re.finditer(
        r"\{\s*((?:0x[0-9A-Fa-f]{2},\s*){6}0x[0-9A-Fa-f]{2})\s*\},\s*/\*\s*(\d+)", text
    ):
        vals = [int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", m.group(1))]
        glyphs[int(m.group(2))] = vals
    return glyphs


font_json = json.dumps({str(k): v for k, v in load_font().items()})

TEMPLATE = r"""<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Ping Pong Scoreboard - Preview</title>
<style>
  :root { color-scheme: dark; }
  html, body { margin: 0; background: #06080b; }
  body {
    font-family: -apple-system, "Segoe UI", "Microsoft YaHei", sans-serif;
    color: #8b98a8;
    display: flex; flex-direction: column; align-items: center;
    padding: 18px 12px 28px;
  }
  .wrap { width: 100%; max-width: 1180px; }
  canvas {
    width: 100%; height: auto; display: block;
    border-radius: 14px;
    box-shadow: 0 18px 60px rgba(0,0,0,.55), 0 0 0 1px #1e2530;
    background: #0A0D12;
    touch-action: manipulation;
    cursor: pointer;
  }
  .bar { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 14px; justify-content: center; }
  .key {
    display: inline-flex; align-items: center; gap: 6px;
    background: #141921; border: 1px solid #262f3d; border-radius: 9px;
    padding: 7px 11px; font-size: 13px; color: #b9c4d2;
  }
  .key b {
    display: inline-block; min-width: 20px; text-align: center;
    background: #1e2530; border: 1px solid #334052; border-radius: 5px;
    padding: 1px 6px; color: #e6edf3; font-weight: 600; font-size: 12px;
  }
  .tip { margin-top: 12px; font-size: 13px; color: #6b7889; text-align: center; line-height: 1.7; }
</style>
</head>
<body>
<div class="wrap">
  <canvas id="cv" width="1280" height="720"></canvas>
  <div class="bar">
    <span class="key"><b>A</b> 左方 +1</span>
    <span class="key"><b>B</b> 右方 +1</span>
    <span class="key"><b>X</b> 撤销</span>
    <span class="key"><b>Y</b> 重置本局</span>
    <span class="key"><b>L</b>/<b>R</b> 局数</span>
    <span class="key"><b>-</b> 重开比赛</span>
  </div>
  <div class="tip">点击画面左半 / 右半也可以加分 · 一局结束后按 <b style="color:#e6edf3">A</b> 进入下一局</div>
</div>

<script>
"use strict";
const W = 1280, H = 720;
const cv = document.getElementById('cv');
const ctx = cv.getContext('2d');

const FONT = /*FONT_JSON*/;

const COL = {
  bg:'#0A0D12', panel:'#141921', panel2:'#1E2530',
  text:'#E6EDF3', muted:'#788696',
  p1:'#FF4D4D', p1dim:'#401A1C', p2:'#34D3FF', p2dim:'#14303C',
  serve:'#FFD640', black:'#000000'
};
const NAME = ['PLAYER 1', 'PLAYER 2'];
const SEG = [0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F];

function fillRect(x,y,w,h,c){
  if(w<=0||h<=0) return;
  ctx.fillStyle=c; ctx.fillRect(x,y,w,h);
}
function outlineRect(x,y,w,h,t,c){
  fillRect(x,y,w,t,c); fillRect(x,y+h-t,w,t,c);
  fillRect(x,y,t,h,c); fillRect(x+w-t,y,t,h,c);
}
function circle(cx,cy,r,c){ ctx.beginPath(); ctx.arc(cx,cy,r,0,Math.PI*2); ctx.fillStyle=c; ctx.fill(); }
function ring(cx,cy,r,th,c){ ctx.beginPath(); ctx.arc(cx,cy,r,0,Math.PI*2); ctx.lineWidth=th; ctx.strokeStyle=c; ctx.stroke(); }
function blendScreen(c,a){ ctx.save(); ctx.globalAlpha=a/255; ctx.fillStyle=c; ctx.fillRect(0,0,W,H); ctx.restore(); }

function textWidth(scale,s){ return s.length===0?0:s.length*6*scale-scale; }
function drawText(x,y,scale,s,c){
  let cx=x;
  for(const raw of s){
    let ch=raw; const code=ch.charCodeAt(0);
    let up=code; if(up>=97&&up<=122) up-=32;
    const g=FONT[up] || FONT[32];
    for(let row=0;row<7;row++){
      const bits=g[row]; if(!bits) continue;
      for(let col=0;col<5;col++){
        if((bits>>col)&1) fillRect(cx+col*scale, y+row*scale, scale, scale, c);
      }
    }
    cx+=6*scale;
  }
}
function textCenter(cx,y,scale,s,c){ drawText(cx-Math.floor(textWidth(scale,s)/2), y, scale, s, c); }

function draw7seg(x,y,w,h,digit,on,off){
  let t=Math.floor(w/6); if(t<6) t=6;
  const ym=y+Math.floor((h-t)/2);
  const xL=x, xR=x+w-t;
  const hx=x+t, hw=w-2*t;
  const tv0=y+t+Math.floor(t/2), tv1=ym-Math.floor(t/2);
  const bv0=ym+t+Math.floor(t/2), bv1=y+h-t-Math.floor(t/2);
  const m=SEG[digit%10];
  const seg=n=>((m>>n)&1)?on:off;
  fillRect(hx,y,hw,t,seg(0));
  fillRect(xR,tv0,t,tv1-tv0,seg(1));
  fillRect(xR,bv0,t,bv1-bv0,seg(2));
  fillRect(hx,y+h-t,hw,t,seg(3));
  fillRect(xL,bv0,t,bv1-bv0,seg(4));
  fillRect(xL,tv0,t,tv1-tv0,seg(5));
  fillRect(hx,ym,hw,t,seg(6));
}

/* ---------------- game state ---------------- */
let g = null;
function resetMatch(){
  g = { s:[0,0], games:[0,0], target:11, bestOf:5, gameNo:1,
        startServer:0, phase:'PLAY', winner:-1, hist:[] };
}
function gamesNeeded(){ return Math.floor((g.bestOf+1)/2); }
function currentServer(){
  const total=g.s[0]+g.s[1];
  const base = total<20 ? Math.floor(total/2) : 10+(total-20);
  return (g.startServer+base) & 1;
}
function pushHist(){
  if(g.hist.length>=512) return;
  g.hist.push({s0:g.s[0],s1:g.s[1],g0:g.games[0],g1:g.games[1],phase:g.phase});
}
function undo(){
  const sn=g.hist.pop(); if(!sn) return;
  g.s[0]=sn.s0; g.s[1]=sn.s1; g.games[0]=sn.g0; g.games[1]=sn.g1;
  g.phase=sn.phase; g.winner=-1;
}
function addPoint(p){
  if(g.phase!=='PLAY') return;
  pushHist();
  g.s[p]++;
  const a=g.s[p], b=g.s[1-p];
  if(a>=g.target && (a-b)>=2){
    g.games[p]++; g.winner=p;
    g.phase = (g.games[p]>=gamesNeeded()) ? 'MATCH' : 'GAME';
  }
}
function nextGame(){
  if(g.phase!=='GAME') return;
  g.s[0]=g.s[1]=0; g.gameNo++; g.startServer^=1;
  g.phase='PLAY'; g.winner=-1; g.hist=[];
}
function resetPoints(){ if(g.phase!=='PLAY') return; g.s[0]=g.s[1]=0; g.hist=[]; }
function cycleBestOf(dir){
  if(!(g.games[0]===0&&g.games[1]===0&&g.s[0]===0&&g.s[1]===0&&g.phase==='PLAY')) return;
  const opts=[3,5,7];
  let idx = g.bestOf===3?0:(g.bestOf===5?1:2);
  idx+=dir; if(idx<0) idx=0; if(idx>2) idx=2;
  g.bestOf=opts[idx];
}
function isGamePoint(p){
  if(g.phase!=='PLAY') return false;
  const a=g.s[p]+1, b=g.s[1-p];
  return a>=g.target && (a-b)>=2;
}
function isMatchPoint(p){ return isGamePoint(p) && (g.games[p]+1>=gamesNeeded()); }

/* ---------------- drawing ---------------- */
function drawPanel(i,x,y,w,h,serving,frame){
  const accent = i===0?COL.p1:COL.p2;
  const dim = i===0?COL.p1dim:COL.p2dim;
  const off = COL.panel;
  fillRect(x,y,w,h,COL.panel);
  outlineRect(x,y,w,h,2,COL.panel2);
  fillRect(x,y,w,6,accent);
  if(serving) fillRect(x,y+h-8,w,8,COL.serve);

  drawText(x+28,y+26,2,NAME[i],accent);
  if(serving) drawText(x+w-28-textWidth(2,'SERVE'),y+26,2,'SERVE',COL.serve);

  const dw=116, dh=196, gap=26, total=2*dw+gap;
  const sx=x+Math.floor((w-total)/2), sy=y+64;
  draw7seg(sx,sy,dw,dh,Math.floor(g.s[i]/10),accent,off);
  draw7seg(sx+dw+gap,sy,dw,dh,g.s[i]%10,accent,off);

  const blink = Math.floor(frame/30)%2===0;
  if(isMatchPoint(i)){
    if(blink) textCenter(x+Math.floor(w/2), y+276, 2, 'MATCH POINT', COL.serve);
  } else if(isGamePoint(i)){
    if(blink) textCenter(x+Math.floor(w/2), y+276, 2, 'GAME POINT', COL.text);
  }

  const need=gamesNeeded(), r=12, sp=44;
  const dotsW=need*(2*r)+(need-1)*(sp-2*r);
  const dx=x+Math.floor((w-dotsW)/2), cy=y+h-56;
  for(let k=0;k<need;k++){
    const cx=dx+r+k*sp;
    if(k<g.games[i]) circle(cx,cy,r,accent);
    else ring(cx,cy,r,3,dim);
  }
}

function drawOverlay(frame){
  blendScreen(COL.black,140);
  const col = g.winner===0?COL.p1:COL.p2;
  const cw=900, ch=360, cx=Math.floor((W-cw)/2), cy=158;
  fillRect(cx,cy,cw,ch,COL.panel);
  fillRect(cx,cy,cw,6,col);
  outlineRect(cx,cy,cw,ch,2,COL.panel2);

  if(g.phase==='GAME'){
    textCenter(W/2, cy+42, 8, 'GAME', COL.text);
    textCenter(W/2, cy+150, 3, NAME[g.winner]+' TAKES THE GAME', col);
    if(Math.floor(frame/30)%2===0) textCenter(W/2, cy+250, 2, 'PRESS A TO CONTINUE', COL.text);
  } else {
    textCenter(W/2, cy+42, 8, 'MATCH', COL.text);
    textCenter(W/2, cy+150, 3, NAME[g.winner]+' WINS', col);
    textCenter(W/2, cy+205, 2, 'GAMES  '+g.games[0]+' - '+g.games[1], COL.muted);
    textCenter(W/2, cy+262, 2, 'MINUS: NEW MATCH    PLUS: EXIT', COL.text);
  }
}

function draw(frame){
  fillRect(0,0,W,H,COL.bg);
  fillRect(0,0,W,92,COL.panel);
  fillRect(0,92,W,2,COL.panel2);

  drawText(40,30,3,'PING PONG',COL.text);
  fillRect(40,78,120,4,COL.p1);
  fillRect(164,78,60,4,COL.p2);

  let buf='BEST OF '+g.bestOf;
  drawText(W-40-textWidth(2,buf),22,2,buf,COL.muted);
  buf='GAME '+g.gameNo+'  TO '+g.target;
  drawText(W-40-textWidth(2,buf),50,2,buf,COL.text);

  const srv=currentServer(), playing=g.phase==='PLAY';
  drawPanel(0,40,110,580,384,playing&&srv===0,frame);
  drawPanel(1,660,110,580,384,playing&&srv===1,frame);

  if(playing){
    const stxt = srv===0 ? 'LEFT SERVING' : 'RIGHT SERVING';
    let pw=Math.max(260, textWidth(2,stxt)+96);
    const px=Math.floor(W/2-pw/2);
    fillRect(px,528,pw,56,COL.panel);
    outlineRect(px,528,pw,56,2,COL.panel2);
    circle(px+26,556,7,COL.serve);
    drawText(px+48,549,2,stxt,COL.serve);
  }

  fillRect(40,612,W-80,2,COL.panel2);
  textCenter(W/2,640,2,'A LEFT+1   B RIGHT+1   X UNDO   Y RESET   L/R BEST OF   - NEW MATCH   + EXIT',COL.muted);

  if(g.phase!=='PLAY') drawOverlay(frame);
}

/* ---------------- input ---------------- */
let frame=0, lastT=0;
function loop(t){
  if(t-lastT >= 33){ lastT=t; frame++; draw(frame); }
  requestAnimationFrame(loop);
}

window.addEventListener('keydown', (e)=>{
  const k=e.key.toLowerCase();
  if(['a','b','x','y','l','r','-','=','+'].includes(k)) e.preventDefault();
  if(k==='a'){ if(g.phase==='PLAY') addPoint(0); else if(g.phase==='GAME') nextGame(); }
  else if(k==='b'){ if(g.phase==='PLAY') addPoint(1); else if(g.phase==='GAME') nextGame(); }
  else if(k==='x'){ undo(); }
  else if(k==='y'){ resetPoints(); }
  else if(k==='l'){ cycleBestOf(-1); }
  else if(k==='r'){ cycleBestOf(1); }
  else if(k==='-'||k==='_'){ resetMatch(); }
});

cv.addEventListener('pointerdown', (e)=>{
  const rect=cv.getBoundingClientRect();
  const x=(e.clientX-rect.left)*(W/rect.width);
  if(g.phase==='PLAY') addPoint(x<640?0:1);
  else if(g.phase==='GAME') nextGame();
});

resetMatch();
requestAnimationFrame(loop);
</script>
</body>
</html>
"""

html = TEMPLATE.replace("/*FONT_JSON*/", font_json)
with open(OUT, "w", encoding="utf-8", newline="\n") as f:
    f.write(html)
print("wrote", OUT, len(html), "bytes")
