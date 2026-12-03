import {e,saveBar} from '/panel_helpers.js';

export async function mount(root,ctx){
 const api=(suffix,body)=>ctx.request('/api/mission-lives'+suffix,body,body===undefined?'GET':'POST');
 const state=await api('');
 if(!state.hosts.length){root.append(e('p','请先在 Battle 服务端安装「原版任务生命次数」后即可设置。'));return;}
 if(!state.missions.length){root.append(e('p','请先在上方「工作目录与配置文件路径」选择本服 WorldServer.ini，再刷新读取原版任务及难度。'));return;}
 const guide=e('section',undefined,'manager-card');
 guide.append(
  e('h2','原版任务生命次数设置'),
  e('p','按以下顺序调整原版各难度的每局生命次数：1. 确认上方已选择本服 WorldServer.ini 并加载任务列表；2. 选择目标 Battle 服务端并勾选启用；3. 在对应任务难度输入 1–99（留空则沿用原版默认值）；4. 点击保存并重启所选 BattleServer 后生效。','muted')
 );
 root.append(guide);
 const hosts=e('select');
 for(const host of state.hosts)hosts.add(new Option(host.name,host.id));
 const enabled=e('input');enabled.type='checkbox';
 const hostLabel=e('label','Battle 服务端');hostLabel.append(hosts);
 const enabledLabel=e('label','启用生命次数覆盖');enabledLabel.append(enabled);
 root.append(hostLabel,enabledLabel,e('p','留空表示沿用原版生命次数；输入 1–99 的整数后点击保存，重启所选 BattleServer 生效。','muted'));
 const filter=e('input');filter.type='search';filter.placeholder='按任务名称、地图或难度编号筛选';
 const entries=e('div');
 root.append(filter,entries);
 const inputs=new Map();
 const groups=new Map();
 for(const mission of state.missions){
  const key=mission.group+'/'+mission.map;
  if(!groups.has(key))groups.set(key,[]);
  groups.get(key).push(mission);
 }
 for(const missions of groups.values()){
  const section=e('details');
  section.append(e('summary','任务组 '+missions[0].group+' · 地图 '+missions[0].map));
  for(const mission of missions){
   const label=e('label',[mission.difficulty,mission.title,'#'+mission.mode_id].filter(Boolean).join(' · '));
   const input=e('input');input.type='number';input.min='1';input.max='99';input.step='1';
   input.placeholder='留空沿用原值';
   input.setAttribute('aria-label',label.textContent+' 生命次数');
   label.append(e('span',' · 原值 '+mission.stock_lives,'muted'),input);
   section.append(label);
   inputs.set(mission.mode_id,{input,label,section,mission});
  }
  entries.append(section);
 }
 filter.oninput=()=>{
  const query=filter.value.trim().toLowerCase();
  const visibility=new Map();
  for(const item of inputs.values()){
   const m=item.mission;
   const match=!query||[m.title,m.map,m.group,m.difficulty,m.mode_id].some(v=>String(v).toLowerCase().includes(query));
   item.label.hidden=!match;
   visibility.set(item.section,match||visibility.get(item.section));
  }
  for(const [section,visible] of visibility){section.hidden=!visible;if(query&&visible)section.open=true;}
 };
 let selected;
 const rules=()=>[...inputs].filter(([,item])=>item.input.value!=='')
  .map(([mode_id,item])=>({mode_id,lives:Number(item.input.value)}));
 const select=()=>{
  selected=state.hosts.find(host=>host.id===hosts.value);
  enabled.checked=selected.details.values.enabled;
  const values=new Map(selected.details.values.rules.split(',').filter(Boolean).map(rule=>rule.split(':').map(Number)));
  for(const [id,item] of inputs)item.input.value=values.get(id)??'';
 };
 select();
 const bar=saveBar(root,ctx,'原版任务生命次数',[{
  title:'任务生命次数规则',snapshot:()=>JSON.stringify([enabled.checked,rules()]),
 }],[{label:'保存生命次数',covers:[0],primary:true,run:async()=>{
  if([...inputs.values()].some(({input})=>!input.checkValidity()))throw new Error('生命次数须为 1–99 的整数');
  selected.details=await api('/policy',{host:selected.id,revisions:selected.details.revisions,enabled:enabled.checked,rules:rules()});
  ctx.message('已保存。重启所选 Battle 服务端后，新开的任务使用该配置。');
 }}]);
 root.append(bar);
 hosts.onchange=()=>{
  if(bar.unsaved().length&&!globalThis.confirm('生命次数有未保存的修改，仍要切换服务端吗？')){hosts.value=selected.id;return;}
  select();bar.markSaved();
 };
}
