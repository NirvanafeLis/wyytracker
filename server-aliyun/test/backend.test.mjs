import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createBackend,parseLrc,stateKey } from '../backend.mjs';

const token='test-token-abcdefghijklmnopqrstuvwxyz';
const playback=(id,extra={})=>({device_id:'desktop-001',song_id:id,title:'same',artist:id,album:'',cover_url:'',status:'playing',position_ms:1000,duration_ms:180000,updated_at:Date.now(),...extra});
const update=(data,auth=token)=>new Request('https://test/update',{method:'POST',headers:{authorization:`Bearer ${auth}`},body:typeof data==='string'?data:JSON.stringify(data)});
const query=()=>new Request('https://test/state?device=desktop-001');
function fixture(){
 const data=new Map(),calls=[];
 const store={async get(key){return structuredClone(data.get(key)||null);},async put(key,value){data.set(key,structuredClone(value));}};
 const fetcher=async url=>{calls.push(url);return Response.json({lrc:{lyric:'[00:01.00]'+new URL(url).searchParams.get('id')},tlyric:{lyric:'[00:01.00]translated'}});};
 return {data,store,calls,handle:createBackend({store,authToken:token,fetcher})};
}
test('authentication, validation, routing, CORS and size limits',async()=>{
 const {handle}=fixture();
 assert.equal((await handle(update(playback('a'),'wrong'))).status,401);
 assert.equal((await handle(update('{bad'))).status,400);
 for(const value of [[],{},playback('a',{position_ms:-1}),playback('a',{position_ms:0.5}),playback('a',{title:'歌'.repeat(100)}),playback('a',{status:'bad'})])assert.equal((await handle(update(value))).status,400);
 assert.equal((await handle(update('x'.repeat(16385)))).status,413);
 assert.equal((await handle(new Request('https://test/update'))).status,405);
 assert.equal((await handle(new Request('https://test/events'))).status,404);
 assert.equal((await handle(new Request('https://test/health'))).status,200);
 const options=await handle(new Request('https://test/state',{method:'OPTIONS'}));assert.equal(options.status,204);assert.equal(options.headers.get('access-control-allow-origin'),'*');
 assert.deepEqual(await(await handle(query())).json(),{status:'stopped',lyrics:[]});
 assert.throws(()=>createBackend({store:{},authToken:''}));
});
test('persistent state, translated lyrics, immutable song cache, no credential/unknown field disclosure',async()=>{
 const {handle,store,calls}=fixture();
 assert.equal((await handle(update(playback('A',{secret:'must-not-leak',lyrics:[{t:'injected'}]})))).status,200);
 let result=await(await handle(query())).json();assert.equal(result.song_id,'A');assert.equal(result.lyrics[0].t,'A');assert.equal(result.lyrics[0].tr,'translated');assert(!('secret'in result));assert(!('AUTH_TOKEN'in result));
 await handle(update(playback('A',{position_ms:2500})));await handle(query());assert.equal(calls.length,1);
 const fresh=createBackend({store,authToken:token,fetcher:()=>{throw Error('must use persistent cache');}});assert.equal((await(await fresh(query())).json()).lyrics[0].t,'A');
 await handle(update(playback('B')));result=await(await handle(query())).json();assert.equal(result.lyrics[0].t,'B');
 await handle(update(playback('B',{status:'stopped'})));assert.deepEqual((await(await handle(query())).json()).lyrics,[]);
});
test('delayed previous lyrics cannot attach to current song or overwrite current progress',async()=>{
 const {store}=fixture();let resolve;const started=new Promise(r=>resolve=r);let finish;
 const handle=createBackend({store,authToken:token,fetcher:()=>{resolve();return new Promise(r=>finish=r);}});
 await handle(update(playback('A')));const pending=handle(query());await started;await handle(update(playback('B',{position_ms:4000})));finish(Response.json({lrc:{lyric:'[00:00]A'}}));
 const value=await(await pending).json();assert.equal(value.song_id,'B');assert.equal(value.position_ms,4000);assert.deepEqual(value.lyrics,[]);
 assert.equal((await store.get(stateKey('desktop-001'))).song_id,'B');
});
test('lyric failure retries, concurrent reads share a fetch, separate devices remain isolated',async()=>{
 const {store}=fixture();let count=0;
 const handle=createBackend({store,authToken:token,fetcher:async()=>{if(++count===1)throw Error('offline');return Response.json({lrc:{lyric:'[00:00]retry'}});}});
 await handle(update(playback('A')));assert.deepEqual((await(await handle(query())).json()).lyrics,[]);
 const results=await Promise.all([handle(query()),handle(query())]);assert.equal((await results[0].json()).lyrics[0].t,'retry');assert.equal(count,2);
 await handle(update(playback('C',{device_id:'second',status:'paused'})));assert.equal((await(await handle(query())).json()).song_id,'A');
});
test('storage errors return retryable status and LRC supports fractions/multiple timestamps',async()=>{
 const handle=createBackend({store:{get:async()=>{throw Error('failure');},put:async()=>{throw Error('failure');}},authToken:token});assert.equal((await handle(query())).status,503);assert.equal((await handle(update(playback('A')))).status,503);
 assert.deepEqual(parseLrc('[00:01.2][00:02:03]text'),[{time:1200,text:'text'},{time:2030,text:'text'}]);
});
