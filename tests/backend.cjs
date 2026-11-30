const fs=require('node:fs'), vm=require('node:vm'), assert=require('node:assert/strict');
const root=require('node:path').resolve(__dirname,'..');
const ts=require(root+'/server/node_modules/typescript');
const state=(id,more={})=>({device_id:'regression',song_id:id,title:'same',artist:id,album:'',cover_url:'',status:'playing',position_ms:0,duration_ms:90000,updated_at:Date.now(),...more});
const update=data=>new Request('https://test/update',{method:'POST',body:typeof data==='string'?data:JSON.stringify(data)});
const compile=file=>{const result=ts.transpileModule(fs.readFileSync(root+'/'+file,'utf8'),{compilerOptions:{module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2022},reportDiagnostics:true});assert.equal(result.diagnostics.length,0);return result.outputText;};
function fixture(source,extra={}) {
 const calls=new Map();
 const context={exports:{},Request,Response,URL,ReadableStream,TextEncoder,AbortSignal,crypto:globalThis.crypto,setInterval,clearInterval,console,...extra,
 fetch:url=>new Promise((resolve,reject)=>{calls.set(new URL(url).searchParams.get('id'),{resolve:lyric=>resolve(Response.json({lrc:{lyric}})),reject});})};
 vm.runInNewContext(source,context);return {...context,calls};
}
(async()=>{
 const source=compile('server/src/index.ts');
 const store=new Map();const tasks=[];
 const f=fixture(source);
 const d={storage:{async get(keys){return new Map(keys.map(k=>[k,store.get(k)]));},async put(key,value){if(typeof key==='string')store.set(key,value);else for(const [k,v] of Object.entries(key))store.set(k,v);}},blockConcurrencyWhile:async fn=>{d.ready=fn();},waitUntil:task=>tasks.push(task)};
 const backend=new f.exports.PlaybackState(d);await d.ready;
 assert.equal((await backend.fetch(update('{bad'))).status,400);
 assert.equal((await backend.fetch(update({status:'playing'}))).status,400);
 assert.equal((await backend.fetch(update(state('A')))).status,200);
 assert.deepEqual((await (await backend.fetch(new Request('https://test/state'))).json()).lyrics,[]);
 await backend.fetch(update(state('B')));
 f.calls.get('B').resolve('[00:00.00]B');await tasks[1];
 f.calls.get('A').resolve('[00:00.00]A');await tasks[0];
 let payload=await (await backend.fetch(new Request('https://test/state'))).json();
 assert.equal(payload.song_id,'B');assert.equal(payload.lyrics[0].t,'B');
 await backend.fetch(update(state('C')));f.calls.get('C').reject(Error('offline'));await tasks[2];
 payload=await (await backend.fetch(new Request('https://test/state'))).json();assert.equal(payload.song_id,'C');assert.deepEqual(payload.lyrics,[]);
 await backend.fetch(update(state('C',{status:'stopped'})));assert.deepEqual((await (await backend.fetch(new Request('https://test/state'))).json()).lyrics,[]);
 const env={AUTH_TOKEN:'test-token',PLAYBACK:{idFromName:name=>name,get:()=>({fetch:request=>backend.fetch(typeof request==='string'?new Request(request):request)})}};
 assert.equal((await f.exports.default.fetch(update(state('')),env)).status,401);
 const bad=update('{bad');bad.headers.set('authorization','Bearer test-token');assert.equal((await f.exports.default.fetch(bad,env)).status,400);
 const valid=update(state('',{status:'paused'}));valid.headers.set('authorization','Bearer test-token');assert.equal((await f.exports.default.fetch(valid,env)).status,200);
 const stream=await f.exports.default.fetch(new Request('https://test/events?device=regression'),env);const streamReader=stream.body.getReader();assert.match(new TextDecoder().decode((await streamReader.read()).value),/data:.*regression/);await streamReader.cancel();
 if(process.argv.includes('--runtime')) {
 const {Miniflare}=require(root+'/server/node_modules/miniflare');
 const mf=new Miniflare({modules:true,script:ts.transpileModule(fs.readFileSync(root+'/server/src/index.ts','utf8'),{compilerOptions:{module:ts.ModuleKind.ES2022,target:ts.ScriptTarget.ES2022}}).outputText,compatibilityDate:'2024-01-01',durableObjects:{PLAYBACK:{className:'PlaybackState',useSQLite:true}},bindings:{AUTH_TOKEN:'test-token'}});
 try {
  assert.equal((await mf.dispatchFetch('http://localhost/update',{method:'POST',body:'{}'})).status,401);
  assert.equal((await mf.dispatchFetch('http://localhost/update',{method:'POST',headers:{authorization:'Bearer test-token'},body:'{bad'})).status,400);
  const r=await mf.dispatchFetch('http://localhost/update',{method:'POST',headers:{authorization:'Bearer test-token'},body:JSON.stringify(state('',{status:'paused'}))});assert.equal(r.status,200);assert.match(r.headers.get('content-type'),/application\/json/);
  const data=await (await mf.dispatchFetch('http://localhost/state?device=regression')).json();assert.equal(data.device_id,'regression');assert.deepEqual(data.lyrics,[]);
  const sse=await mf.dispatchFetch('http://localhost/events?device=regression');const reader=sse.body.getReader();const initial=await reader.read();assert.match(new TextDecoder().decode(initial.value),/data:.*regression/);await reader.cancel();
 } catch(e) {
  if(e.code!=='ERR_RUNTIME_FAILURE')throw e;
  console.log('LIMIT: local Workers runtime could not start; remaining backend checks use simulated storage and requests.');
 } finally {await mf.dispose().catch(()=>{});}
 }
 const assetRequests=[];const assets={fetch:async request=>{assetRequests.push(new URL(request.url).pathname);return new Response('asset');}};
 assert.equal(await(await f.exports.default.fetch(new Request('https://test/'),{...env,ASSETS:assets})).text(),'asset');
 assert.equal(assetRequests[0],'/remote.html');
 await f.exports.default.fetch(new Request('https://test/app.js'),{...env,ASSETS:assets});assert.equal(assetRequests[1],'/app.js');
 console.log('PASS: Cloudflare authentication, malformed input, SSE cleanup, stale lyrics rejection and static website routing.');
})().catch(e=>{console.error(e);process.exitCode=1;});
