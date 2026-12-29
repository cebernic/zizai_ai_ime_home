const fs=require('node:fs'), assert=require('node:assert/strict'), {read,pick}=require('../abc/stats.cjs')
for (const [test,tag] of Object.entries({'CUDA.020m':'rtx20m','CUDA.0200m':'rtx200m','CUDA.0800m':'rtx800m','NPU20m':'npu20m','GPU.020m':''})){
 const data=read('../fullguard/'+test), prev=tag?pick(read(tag),'A'):[];
 assert.equal(data.length,250)
 let differences=0;
 for(const d of data){
 const ranking=d.Result.ranking, raw=ranking.slice().sort((a,b)=>b.score-a.score);
 if(ranking.some(x=>x.protected)){
 assert.ok(ranking[0].protected); assert.deepEqual(raw.filter(x=>!x.protected),ranking.slice(1));assert.equal(ranking[0].genScore, Math.max(...ranking.map(x=>x.genScore)))
 }else assert.deepEqual(raw,ranking);
 if(prev[d.Index]){assert.equal(prev[d.Index].Key,d.Key);if(prev[d.Index].ranking[0]?.word!==raw[0]?.word)differences++}
 assert.equal(new Set(ranking.map(x=>x.word)).size,ranking.length)
 for(let x of ranking)assert.ok(Math.abs(x.score-x.genScore-1.6*x.lmScore)<1e-6)
 d.before=raw.findIndex(x=>x.word===d.Want)+1;d.after=ranking.findIndex(x=>x.word===d.Want)+1
 }
 function count(a){return ['before','after'].map(k=>[1,4].map(n=>a.filter(d=>d[k]>0&&d[k]<=n).length).join('/')).join(' -> ')}
 console.log(test,'base',count(data.slice(0,210)), 'new',count(data.slice(210)),'prev mismatches',differences)
}
