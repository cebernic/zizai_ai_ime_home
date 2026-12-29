const { chromium }=require("C:/Users/siber/AppData/Local/npm-cache/_npx/e41f203b7505f1fb/node_modules/playwright");
const assert=require('node:assert/strict'), cp=require('node:child_process'), rl=require('node:readline');
const lab=cp.spawn('dist/ZiZAI.exe',['-headless'],{windowsHide:true,stdio:['ignore','pipe','inherit']});
(async()=>{let b;try{
const url=await new Promise((ok,no)=>{rl.createInterface({input:lab.stdout}).on('line',s=>{if(s.startsWith('http://127.0.0.1:'))ok(s)});lab.on('exit',()=>no(Error('DevLab exited')));setTimeout(()=>no(Error('timeout starting DevLab')),15000).unref()});
b=await chromium.launch({headless:true});const page=await b.newPage({viewport:{width:1250,height:980}});const errors=[];page.on('pageerror',e=>errors.push(e.message));await page.goto(url);await page.waitForFunction(()=>document.querySelector('#info').textContent.includes('SHA-256'));
console.log(await page.locator('#core').textContent(),await page.locator('#info').textContent());
const left="通过短小精悍的";
await page.fill('#edit',left);
await page.fill('#py','zhuanshumoxing');
await page.waitForFunction(()=>document.querySelector('#scores tr td')?.textContent==='专属模型');
await page.locator('#evidence summary').click();
console.log(await page.locator('#timing').textContent());
const words=[];
for(let i=0;i<3;i++){
 if(i){await page.locator('#next').click();await page.waitForFunction(n=>document.querySelector('#page').textContent.includes('第 '+n+' 页'),i+1)}
 const rows=await page.locator('#scores tr').evaluateAll(rs=>rs.map(r=>Array.from(r.cells,c=>c.textContent)));
 console.log(i+1,rows);
 assert.equal((await page.locator('#scoreNote').textContent()).includes('全拼首选保护已触发'),i===0);
 if(i===0)assert.equal(rows[1][0],'战术模型');assert.equal(rows.length,i===2?2:4);
 for(const [w,g,l,t] of rows){words.push(w);assert.ok(Math.abs(Number(g)+1.6*Number(l)-Number(t))<0.00025)}
}
assert.equal(new Set(words).size,10);
await page.locator('#prev').click();await page.locator('#prev').click();await page.locator('#py').press('Space');
assert.equal(await page.inputValue('#edit'),left+'专属模型');
assert.equal(await page.inputValue('#after'),'');
assert.deepEqual(errors,[]);console.log('PASS');
}finally{if(b)await b.close();lab.kill()}})().catch(e=>{console.error(e);process.exitCode=1})
