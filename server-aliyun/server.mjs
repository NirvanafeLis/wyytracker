import http from 'node:http';
import OSS from 'ali-oss';
import CredentialModule from '@alicloud/credentials';
import { createBackend } from './backend.mjs';

const Credential=CredentialModule.default||CredentialModule;
const {OSS_BUCKET,OSS_REGION,AUTH_TOKEN}=process.env;
if(!OSS_BUCKET||!/^oss-[a-z0-9-]+$/.test(OSS_REGION||''))throw Error('OSS_BUCKET and OSS_REGION are required');
const credential=process.env.ALIBABA_CLOUD_CREDENTIALS_URI?new Credential({type:'credentials_uri',credentialsURI:process.env.ALIBABA_CLOUD_CREDENTIALS_URI}):new Credential();
const client=new OSS({bucket:OSS_BUCKET,region:OSS_REGION,secure:true,internal:process.env.OSS_INTERNAL==='true',authorizationV4:true,timeout:10000,
  refreshSTSToken:async()=>{
    const value=await credential.getCredential();
    return {accessKeyId:value.accessKeyId,accessKeySecret:value.accessKeySecret,stsToken:value.securityToken};
  },refreshSTSTokenInterval:60000,
  ...await (async()=>{const value=await credential.getCredential();return {accessKeyId:value.accessKeyId,accessKeySecret:value.accessKeySecret,stsToken:value.securityToken};})()
});
const store={
  async get(key){try{const result=await client.get(key);if(result.content.length>1048576)throw Error('object too large');return JSON.parse(result.content.toString('utf8'));}catch(error){if(error.code==='NoSuchKey')return null;throw error;}},
  async put(key,value){await client.put(key,Buffer.from(JSON.stringify(value)),{headers:{'Content-Type':'application/json; charset=utf-8','Cache-Control':'no-store'}});}
};
const handle=createBackend({store,authToken:AUTH_TOKEN});
const server=http.createServer(async(req,res)=>{
  try{
    if(req.method==='POST'&&Number(req.headers['content-length'])>16384){res.writeHead(413,{'content-type':'application/json'});res.end('{"error":"too_large"}');req.resume();return;}
    const chunks=[];let size=0;
    for await(const chunk of req){size+=chunk.length;if(size>16384){res.writeHead(413,{'content-type':'application/json'});res.end('{"error":"too_large"}');req.resume();return;}chunks.push(chunk);}
    const headers=new Headers();for(const [key,value] of Object.entries(req.headers))if(value!==undefined)headers.set(key,Array.isArray(value)?value.join(','):value);
    const request=new Request(new URL(req.url,'http://localhost'),{method:req.method,headers,...(['GET','HEAD'].includes(req.method)?{}:{body:Buffer.concat(chunks)})});
    const result=await handle(request);res.writeHead(result.status,Object.fromEntries(result.headers));res.end(Buffer.from(await result.arrayBuffer()));
  }catch{if(!res.headersSent)res.writeHead(500,{'content-type':'application/json'});res.end('{"error":"internal_error"}');}
});
server.requestTimeout=15000;server.headersTimeout=10000;server.listen(Number(process.env.PORT||9000),'0.0.0.0');
