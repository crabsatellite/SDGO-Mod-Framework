import {e,button,field,download,saveBar} from '/panel_helpers.js';
export async function mount(root,ctx){
 let state=await ctx.request('/api/profile');let profile=state.profile||{schema_version:2,udp_bind_ip:'127.0.0.1',login:{logical_ip:'127.0.0.1',logical_port:5001,external_host:'',external_port:''},udp:[]};
 const guide=e('section',undefined,'manager-card');
 const steps=e('ol');steps.style.margin='8px 0 0';steps.style.paddingLeft='20px';steps.style.lineHeight='1.8';
 for(const text of [
  '第 1 步：在 Sakura FRP 面板建立 1 条 TCP 隧道（指向下方登录服端口）和若干条连续本地端口的 UDP 隧道，然后把公网地址与端口填到下面。',
  '第 2 步：在本机「中继服 (Agent)」目录单独配置 Agent UDP 端口池（sdgo/mods/agent_udp_pool），与这里的本地端口范围保持一致，并重启 AgentServer.exe。（注意：本页面只生成客户端联机包，不会自动修改 AgentServer。）',
  '第 3 步：点击底部「导出玩家配置包（先保存）」得到 SDGO-player-connection.zip，发给玩家直接解压到游戏根目录（含 GOnline.exe），再让玩家开启「客户端网络映射（FRP 联机）」即可。'
 ]){steps.append(e('li',text));}
 guide.append(e('h2','三步完成 FRP 联机配置'),steps);
 root.append(guide);
 const box=e('section',undefined,'manager-card');box.append(e('h2','服主端点配置'),e('p','填写服务端原登录端口与你在 Sakura FRP 面板中申请的公网隧道地址。玩家只接收导出的客户端配置包，不需要自己填端口或登录 Sakura。','intro'));
 const grid=e('div',undefined,'settings-grid'),inputs={};
 for(const [key,label,value,type,placeholder] of [
  ['ip','服务端原登录 IP（一般填 127.0.0.1 或内网登录服 IP）',profile.login.logical_ip,'text','127.0.0.1'],
  ['port','服务端原登录端口（例如 5001）',profile.login.logical_port??'','number','5001'],
  ['external','Sakura TCP 公网域名或 IP',profile.login.external_host,'text','例如 frp-xxx.top'],
  ['externalPort','Sakura TCP 公网端口（必填，1–65535，不能填 0）',(profile.login.external_port===null||profile.login.external_port===undefined||profile.login.external_port==='')?'':profile.login.external_port,'number','必填 (1-65535)'],
  ['bind','Agent 通告 IP（一般填 127.0.0.1）',profile.udp_bind_ip,'text','127.0.0.1']
 ]){const f=field(label,value,type);if(placeholder)f.input.placeholder=placeholder;grid.append(f.box);inputs[key]=f.input;}box.append(grid);root.append(box);
 const pool=e('section',undefined,'manager-card');pool.append(e('h2','UDP 端口池（至少添加 1 条，本地端口须连续且 ≥ 1024）'),e('p','每行对应 1 条 Sakura UDP 隧道：本地端口必须连续（如 10001、10002…），Sakura UDP 公网端口请填写实际分配的端口号（不能填 0）。','muted'));const table=e('div');pool.append(table);root.append(pool);let udpInputs=[];
 function renderPool(){table.replaceChildren();udpInputs=[];profile.udp.forEach((row,index)=>{const r=e('div',undefined,'settings-grid'),entry={};for(const [key,title,type,placeholder] of [['local_port','本地端口（连续整数）','number','例如 10001'],['external_host','Sakura UDP 公网地址','text','例如 frp-xxx.top'],['external_port','Sakura UDP 公网端口（不能填 0）','number','必填 (1-65535)']]){const f=field(title,(row[key]===null||row[key]===undefined||row[key]==='')?'':row[key],type);if(placeholder)f.input.placeholder=placeholder;r.append(f.box);entry[key]=f.input;}r.append(button('删除此端口',()=>{capture();profile.udp.splice(index,1);renderPool();},ctx));udpInputs.push(entry);table.append(r);});}
 function capture(){profile.udp=udpInputs.map(row=>Object.fromEntries(Object.entries(row).map(([k,v])=>{const val=v.value.trim();return [k,k.includes('port')?(val===''?'':Number(val)):val];})));}
 pool.append(button('添加 UDP 端口',()=>{capture();profile.udp.push({local_port:(profile.udp.at(-1)?.local_port||10000)+1,external_host:inputs.external.value.trim(),external_port:''});renderPool();},ctx));renderPool();
 function requireText(raw,label){const text=String(raw??'').trim();if(!text)throw Error('请填写「'+label+'」');return text;}
 function requirePort(raw,label){const text=String(raw??'').trim();if(!text)throw Error('请填写「'+label+'」（1–65535 的整数，不能留空或填 0）');const num=Number(text);if(!Number.isInteger(num)||num<1||num>65535)throw Error('「'+label+'」必须是 1 到 65535 之间的整数（不能填 0）');return num;}
 async function save(){capture();const logicalIp=requireText(inputs.ip.value,'服务端原登录 IP'),logicalPort=requirePort(inputs.port.value,'服务端原登录端口'),externalHost=requireText(inputs.external.value,'Sakura TCP 公网域名或 IP'),externalPort=requirePort(inputs.externalPort.value,'Sakura TCP 公网端口'),bindIp=requireText(inputs.bind.value,'Agent 通告 IP');if(!profile.udp.length)throw Error('UDP 端口池至少需要添加 1 条端口记录');const udp=profile.udp.map((row,i)=>{const n=i+1;return {local_port:requirePort(row.local_port,'第 '+n+' 行 UDP 本地端口'),external_host:requireText(row.external_host,'第 '+n+' 行 UDP 公网地址'),external_port:requirePort(row.external_port,'第 '+n+' 行 UDP 公网端口')};});profile.login={...profile.login,logical_ip:logicalIp,logical_port:logicalPort,external_host:externalHost,external_port:externalPort};profile.udp_bind_ip=bindIp;profile.udp=udp;state=await ctx.request('/api/profile',{profile,revision:state.revision});ctx.message('FRP 配置已保存。导出并分发给玩家后，客户端需重启游戏，中继服 (Agent) 也需同步配置并重启。');}
 // The save buttons stay in view at the bottom of the page, however long the UDP pool grows.
 const values=()=>JSON.stringify([...root.querySelectorAll('input')].map(n=>n.value));
 root.append(saveBar(root,ctx,'FRP 配置与分发',[{title:'服主端点与 UDP 端口池',snapshot:values}],[
  {label:'导出玩家配置包（先保存）',covers:[0],run:async()=>{await save();await download(await ctx.request('/api/export',{}),'SDGO-player-connection.zip');ctx.message('已保存并导出玩家配置包，请在浏览器下载中查看（解压到游戏根目录后使用）。');}},
  {label:'保存配置',covers:[0],primary:true,run:save}],
  '改完点「保存配置」；导出玩家配置包会先保存。注意：本页只生成客户端配置包，Agent UDP 端口池需在「中继服 (Agent)」另行设置并重启 AgentServer。'));
}
