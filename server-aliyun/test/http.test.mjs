import { test } from 'node:test';
import assert from 'node:assert/strict';
import http from 'node:http';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { setTimeout as pause } from 'node:timers/promises';

test('real HTTP bootstrap with temporary credentials, health, auth, malformed bodies and upload cap',async()=>{
 const credentialServer=http.createServer((req,res)=>{res.setHeader('content-type','application/json');res.end(JSON.stringify({AccessKeyId:'local-test-id',AccessKeySecret:'local-test-secret',SecurityToken:'local-test-token',Expiration:new Date(Date.now()+3600000).toISOString()}));});
 credentialServer.listen(0,'127.0.0.1');await once(credentialServer,'listening');
 const probe=http.createServer();probe.listen(0,'127.0.0.1');await once(probe,'listening');const port=probe.address().port;await new Promise(r=>probe.close(r));
 const token='test-token-abcdefghijklmnopqrstuvwxyz';
 const child=spawn(process.execPath,['server.mjs'],{cwd:new URL('..',import.meta.url),windowsHide:true,env:{...process.env,AUTH_TOKEN:token,OSS_BUCKET:'local-test-bucket',OSS_REGION:'oss-cn-hongkong',PORT:String(port),ALIBABA_CLOUD_CREDENTIALS_URI:`http://127.0.0.1:${credentialServer.address().port}/credentials`}});
 let output='';child.stderr.on('data',data=>output+=data);const base=`http://127.0.0.1:${port}`;
 try{
  let health;for(let i=0;i<100;++i){try{health=await fetch(base+'/health');break;}catch{if(child.exitCode!==null)throw Error(output);await pause(50);}}
  assert(health,'server did not start: '+output);assert.deepEqual(await health.json(),{ok:true});
  assert.equal((await fetch(base+'/update',{method:'POST',body:'{}'})).status,401);
  assert.equal((await fetch(base+'/update',{method:'POST',headers:{authorization:`Bearer ${token}`},body:'{bad'})).status,400);
  assert.equal((await fetch(base+'/update',{method:'POST',headers:{authorization:`Bearer ${token}`},body:'x'.repeat(20000)})).status,413);
  assert.equal((await fetch(base+'/state',{method:'OPTIONS'})).status,204);
  assert.equal((await fetch(base+'/events')).status,404);
 }finally{
  if(child.exitCode===null){const exited=once(child,'exit');child.kill();await exited;}
  await new Promise(r=>credentialServer.close(r));
 }
});
