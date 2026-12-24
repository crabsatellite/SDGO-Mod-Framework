import {icon, enhance, chip, led, applyArt} from '/ui.js';
import {setDisplayUtcOffset,reviewChange} from '/panel_helpers.js';
import {imagePreview} from '/image_preview.js';
const $=id=>document.getElementById(id);
const ROLES={client:'游戏客户端',battle:'对战服 (Battle)',agent:'中继服 (Agent)',world:'世界服 (World)'};
const OWNER_KEY='sdgo-manager-owner-tools';
let state, token, hostId, panelCleanup=()=>{}, activePanel=null, archiveView=false, navigation=0, guard=null, messageTimer=0;
function element(tag, text, cls){const node=document.createElement(tag);if(text!==undefined)node.textContent=text;if(cls)node.className=cls;return node;}
// Results float above the page, so they are seen wherever it is scrolled: successes fade, errors and
// progress ("…") stay until replaced or closed.
function message(text,error=false){
 const box=$('manager-message');clearTimeout(messageTimer);$('manager-message-text').textContent=text;
 box.classList.toggle('error',error);box.classList.toggle('is-visible',!!text);
 if(text&&!error&&!/(…|\.\.\.)$/.test(text))messageTimer=setTimeout(()=>box.classList.remove('is-visible'),6000);
}
$('manager-message-close').onclick=()=>{clearTimeout(messageTimer);$('manager-message').classList.remove('is-visible');};
// The open page may hold unsaved edits (a settings form, a panel): guard() describes them, or returns ''.
function leave(){
 const pending=guard?guard():'';
 if(pending&&!confirm(pending+'\n\n离开后这些修改会丢失。确定离开吗？'))return false;
 guard=null;return true;
}
window.addEventListener('beforeunload',event=>{if(guard&&guard())event.preventDefault();});
// Long pages get a bar of their sections under the header, and a way back to the top.
const STICKY=new ResizeObserver(()=>{const header=document.querySelector('.manager-header').offsetHeight,index=$('page-index').hidden?0:$('page-index').offsetHeight;
 document.documentElement.style.setProperty('--mm-header-h',header+'px');document.documentElement.style.setProperty('--mm-sticky-top',(header+index)+'px');});
STICKY.observe(document.querySelector('.manager-header'));STICKY.observe($('page-index'));
let indexTimer=0,indexed=[];
function sections(){
 const found=[...$('content').querySelectorAll('.manager-card > h2, .provider-root section > h2')];
 // Panels drawn in an open shadow root (rewards and the like) list their section headings too.
 for(const host of $('content').querySelectorAll('.provider-root'))if(host.shadowRoot)found.push(...host.shadowRoot.querySelectorAll('section > h2'));
 const at=h=>{const r=h.getBoundingClientRect();return [Math.round(r.top),r.left];};
 return found.filter(h=>!h.closest('.mod-card,.support-box')&&h.textContent.trim()).sort((a,b)=>{const [ay,ax]=at(a),[by,bx]=at(b);return ay-by||ax-bx;});
}
function stickyTop(){return parseFloat(getComputedStyle(document.documentElement).getPropertyValue('--mm-sticky-top'))||140;}
function buildIndex(){
 const found=sections(),long=document.documentElement.scrollHeight>innerHeight*1.6,bar=$('page-index');
 indexed=found.length>=3&&long?found:[];bar.hidden=!indexed.length;
 bar.replaceChildren(...(indexed.length?[element('span','本页','page-index-label')]:[]),...indexed.map(h=>{const b=element('button',h.textContent.trim(),'page-index-item');b.type='button';b.onclick=()=>scrollTo({top:h.getBoundingClientRect().top+scrollY-stickyTop()-16,behavior:'smooth'});return b;}));
 markIndex();
}
function markIndex(){
 const top=stickyTop();let current=0;
 // Side-by-side sections share a row: the row's first (leftmost) heading stands for it.
 let row=null;indexed.forEach((h,i)=>{const y=h.getBoundingClientRect().top;if(y<=top+24&&(row===null||Math.abs(y-row)>4)){current=i;row=y;}});
 [...$('page-index').querySelectorAll('.page-index-item')].forEach((b,i)=>b.classList.toggle('is-active',i===current));
 $('to-top').hidden=scrollY<600;
}
new MutationObserver(()=>{clearTimeout(indexTimer);indexTimer=setTimeout(buildIndex,250);}).observe($('content'),{childList:true,subtree:true});
window.addEventListener('scroll',markIndex,{passive:true});window.addEventListener('resize',()=>{clearTimeout(indexTimer);indexTimer=setTimeout(buildIndex,250);});
$('to-top').onclick=()=>scrollTo({top:0,behavior:'smooth'});
async function request(path,body,method='POST',extra={}){
 const response=await fetch(path,body===undefined?{}:{method,headers:{'Content-Type':'application/json','X-ModManager-Token':token,...extra},body:JSON.stringify(body)});
 const type=response.headers.get('Content-Type')||'';
 if(!type.includes('json')){if(!response.ok)throw Error('请求失败');return response;}
 const result=await response.json();
 if(!response.ok&&result.change_review){if(!await reviewChange(result.change_review))throw Error('已取消，本次没有提交变更');return request(path,body,method,{...extra,'X-Change-Review':result.change_review.review});}
 if(!response.ok)throw Error(result.error||'请求失败');return result;
}
function button(text,fn,cls=''){const b=element('button',text,cls);b.onclick=()=>Promise.resolve().then(fn).catch(e=>message(e.message,true));return b;}
function clear(){panelCleanup();panelCleanup=()=>{};guard=null;$('content').replaceChildren();message('');}
function selectedHost(){return state.hosts.find(h=>h.id===hostId)||state.hosts[0];}
function developer(){return state.mode==='developer';}
// Owner tools (shop, operators, rewards, background work) only matter once a server is managed.
function hasServer(){return state.hosts.some(h=>h.role!=='client');}
function ownerTools(){return developer()||hasServer()||localStorage.getItem(OWNER_KEY)==='1';}
function accept(value){state=value;setDisplayUtcOffset(value.timezone?.effective_offset_minutes);hostId=selectedHost()?.id;renderFrame();}
function renderFrame(){
 const dev=developer(),owner=ownerTools();
 $('change-mode').textContent=dev?'关闭开发者选项':'开发者选项';$('eyebrow').textContent=dev?'开发者调试视图':(owner?'服主管理与维护':'客户端功能管理');
 const notice=document.querySelector('.owner-notice');if(notice)notice.hidden=activePanel!==null;
 $('host-select').replaceChildren(...state.hosts.map(h=>{const o=new Option(h.name+' · '+(dev?h.role:ROLES[h.role]),h.id);o.selected=h.id===hostId;return o;}));
 $('host-select').hidden=!state.hosts.length;
 $('nav-mods').classList.toggle('selected',activePanel===null&&!archiveView);$('nav-archive').classList.toggle('selected',activePanel===null&&archiveView);$('nav-services').classList.toggle('selected',activePanel==='services');
 $('nav-updates').classList.toggle('selected',activePanel==='updates');
 $('game-provider-nav').replaceChildren();$('provider-nav').replaceChildren();
 for(const panel of state.panels||[]){
  const item=button(panel.title,()=>leave()&&showProvider(panel.id),'nav-item ui-nav-item'+(activePanel===panel.id?' selected':''));
  item.prepend(icon(panel.id));
  (panel.nav_group==='game'?$('game-provider-nav'):$('provider-nav')).append(item);
 }
 $('owner-group').hidden=!owner;$('owner-show').hidden=owner;$('owner-hide').hidden=dev||hasServer();
 document.body.classList.toggle('is-developer',dev);$('ui-kit-link').hidden=!dev;enhance();
}
function supportActions(context){
 const box=element('section',undefined,'support-box'),actions=element('div',undefined,'actions ai-actions');
 box.append(element('h3','遇到问题？'),element('p','复制一份不含密码的说明，交给 DeepSeek 等 AI 帮你配置、排查，或整理成 Bug 报告。','muted'));
 for(const [kind,label] of [['configure','复制给 AI 配置 / 排查'],['bug','发现 Bug，复制报告']]){const support=button(label,async()=>{const value=await request('/api/ai-context',{...context,kind});try{await navigator.clipboard.writeText(value.text);message('已复制，可以粘贴给 DeepSeek 或其他 AI。');}catch{const d=document.createElement('dialog'),t=document.createElement('textarea');t.value=value.text;d.append(element('h2','给 AI 的说明'),t,button('关闭',()=>d.close()));document.body.append(d);d.showModal();t.select();}},'quiet');support.prepend(icon(kind==='bug'?'bug':'copy'));actions.append(support);}
 box.append(actions);return box;
}
function importButton(host){
 const file=document.createElement('input');file.type='file';file.accept='.zip';file.hidden=true;
 file.onchange=async()=>{try{const bytes=new Uint8Array(await file.files[0].arrayBuffer());let text='';for(let i=0;i<bytes.length;i+=8192)text+=String.fromCharCode(...bytes.subarray(i,i+8192));const result=await request('/api/import',{host:host.id,package:btoa(text)});accept(result.state);showMods(archiveView);message('功能扩展包已导入，平时照常打开游戏即可。');}catch(error){message(error.message,true);}};
 const importer=button('导入功能扩展包',()=>file.click(),'ui-btn is-ghost is-small');importer.title='导入机体、副官、地图等客户端功能包（.zip）。FRP 联机包请直接解压到游戏根目录；服主在线配置地址请在左下角「更新」页粘贴。';importer.prepend(icon('import'));
 const wrap=element('span');wrap.append(file,importer);return wrap;
}
function howItWorks(steps){
 const box=element('div',undefined,'how-it-works');
 for(const [title,text] of steps){const step=element('div',undefined,'how-step');step.append(element('b',title),element('span',text));box.append(step);}
 return box;
}
function developerProtocol(value){
 const card=element('section',undefined,'manager-card developer-protocol'),details=element('details'),summary=element('summary','开发者协议');
 const body=element('div',undefined,'settings-grid');
 const add=(key,item)=>{
  const box=element('div',undefined,'settings-field'),label=element('span',key,'field-head');
  if(item!==null&&typeof item==='object'){
   const nested=element('details');nested.append(element('summary',Array.isArray(item)?item.length+' 项':'查看结构'),element('pre',JSON.stringify(item,null,2),'release-notes'));box.append(label,nested);
  }else box.append(label,element('code',item===null?'null':String(item),'field-help'));
  body.append(box);
 };
 if(value&&typeof value==='object')for(const [key,item] of Object.entries(value))add(key,item);else add('value',value);
 details.append(summary,body);card.append(details);return card;
}
function categorySwitches(host){
 const box=element('details',undefined,'manager-card batch-switches');box.append(element('summary','分类总开关（排查问题用）'));
 box.append(element('p','临时一键关闭当前目录的全部玩法扩展或联机功能；重新打开总开关即可恢复原本勾选的单项设置。','muted'));
 const row=element('div',undefined,'batch-row');
 for(const [key,title] of [['gameplay','全部游戏扩展'],['network','全部联机功能']]){const label=element('label',title),input=document.createElement('input');input.type='checkbox';input.className='ui-switch';input.checked=host.categories[key];
  input.onchange=async()=>{try{accept(await request('/api/category',{host:host.id,category:key,enabled:input.checked,revision:host.global_revision}));showMods();message('已保存，重新打开对应游戏或服务器后生效。');}catch(e){input.checked=!input.checked;message(e.message,true);}};label.prepend(input);row.append(label);}
 box.append(row);if(!host.categories.gameplay||!host.categories.network)box.open=true;return box;
}
function showMods(isArchive=false){
 ++navigation;
 archiveView=isArchive===true;activePanel=null;renderFrame();clear();$('page-title').textContent=archiveView?'内置修复':'游戏功能';const root=$('content'),host=selectedHost();document.querySelector('.host-tools').hidden=false;
 if(!host){const blank=element('section',undefined,'empty-state'),art=element('div',undefined,'ui-art');applyArt(art,'squad');blank.append(art,element('small','欢迎使用 SDGO','eyebrow ui-eyebrow'),element('h2','从你的游戏目录开始'),element('p','选择已经安装好的客户端，就能看到可用的 Mod。游戏仍按原来的方式启动。'),button('选择游戏目录',openPath,'ui-btn is-primary is-large'));root.append(blank);return;}
 const listed=archiveView?host.archive:host.mods,enabled=listed.filter(mod=>mod.enabled).length;
 const summary=element('section',undefined,'hangar-summary'),info=element('div',undefined,'summary-info');
 info.append(element('strong',host.name),chip(ROLES[host.role]||host.role,'blue'),element('span',archiveView?listed.length+' 项自动修复':'已启用 '+enabled+' / '+listed.length,'muted'));
 summary.append(info);
 if(host.role==='client'&&!archiveView){
  summary.append(importButton(host));
  if(host.runtime_mode==='owner'){const laa=button('4GB 大内存支持 (LAA)',()=>configureClientMemory(host),'ui-btn is-ghost');laa.title='开启或关闭客户端 4GB 内存上限（安装大型自定义地图或高清包建议开启）';summary.append(laa);}
 }
 root.append(summary);
 if(host.inventory_error)root.append(element('p',host.inventory_error,'error'));
 if(archiveView)root.append(element('p','这些崩溃、输入法与断线修复会自动运行，平时无需调整。如需排查问题临时关闭某项，请先点左下角「开发者选项」。','intro'));
 else root.append(howItWorks([['开关','点一下立即保存，不需要再按保存'],['生效','重新启动对应的游戏或服务器后生效'],['设置','进入详细参数，改完点「保存设置」']]));
 const grid=element('div',undefined,'mod-grid');
 let order=0;
 for(const mod of listed){
  const card=element('section',undefined,'mod-card ui-boot'+(mod.enabled?'':' is-off')+(mod.blocked_by.length?' is-blocked':'')),top=element('div',undefined,'mod-top'),name=element('div');card.style.setProperty('--i',order++);
  name.append(element('h2',mod.title));if(developer())name.append(element('span',mod.id+(mod.version?' · v'+mod.version:''),'mod-code'));top.append(name);
  const toggle=document.createElement('input');toggle.type='checkbox';toggle.className='ui-switch';toggle.checked=mod.enabled;toggle.ariaLabel=(mod.enabled?'关闭 ':'启用 ')+mod.title;toggle.title=mod.enabled?'已启用':'已关闭';
  const locked=archiveView&&!developer();
  toggle.onchange=async()=>{try{const next=await request('/api/toggle',{host:host.id,mod:mod.id,enabled:toggle.checked,revision:{global:host.global_revision,manifest:mod.revision}});accept(next);showMods(archiveView);message('已保存：「'+mod.title+'」已'+(toggle.checked?'开启':'关闭')+'。重新启动对应游戏或服务器后生效。');}catch(e){toggle.checked=!toggle.checked;message(e.message,true);}};
  top.append(locked?chip(mod.enabled?'自动生效':'已关闭',mod.enabled?'green':undefined):toggle);card.append(top,element('p',mod.description||'暂无说明。'));
  const foot=element('div',undefined,'mod-foot'),notes=element('div',undefined,'mod-meta');
  if(mod.blocked_by.length)notes.append(chip('已被分类总开关关闭','amber'));
  const runtimeLabels={active:'运行中 · 已生效',disabled:'运行中 · 已停用',pending_restart:'待重启游戏／服务后生效',stopped:'未运行（启动后生效）',unknown:'运行中（旧版框架无法回传状态）',failed:'加载失败（请看日志）'};
  if(mod.runtime)notes.append(chip(runtimeLabels[mod.runtime.status]||'运行状态未确认',mod.runtime.status==='active'?'green':mod.runtime.status==='failed'?'amber':undefined));
  if(mod.distribution==='owner')notes.append(chip('本服专属补丁（随服主更新分发）','blue'));
  else if(!mod.redistributable)notes.append(chip('仅本地 · 禁止导出','amber'));
  const configurable=!archiveView&&mod.settings_count>0;
  const open=button(configurable?'设置':'说明',()=>showSettings(host.id,mod.id),configurable?'ui-btn is-blue is-small':'ui-btn is-ghost is-small');open.prepend(icon(configurable?'settings':'archive'));
  foot.append(notes,open);card.append(foot);grid.append(card);
 }
 if(!listed.length)root.append(element('section',installing.has(host.id)?'正在自动安装框架，装好后这里会列出可管理的功能。':archiveView?'这个目录没有内置自动修复项。':host.role==='client'?'这个目录还没有安装可管理的功能。可点击上方「导入功能扩展包」，或在左下角「更新」粘贴服主配置地址。':'这个目录还没有安装可管理的功能。','empty-state'));
 else root.append(grid);
 if(!archiveView&&listed.length)root.append(categorySwitches(host));
}
async function configureClientMemory(host){
 const current=await request('/api/client-memory?'+new URLSearchParams({host:host.id}));
 const stateText=current.enabled?'已开启':'未开启';
 const action=current.enabled?'关闭':'开启';
 if(!confirm('当前客户端 4GB 大内存支持（LAA）：'+stateText+'。\n确定要'+action+'吗？操作前请先关闭游戏。'))return;
 const saved=await request('/api/client-memory',{host:host.id,enabled:!current.enabled,sha256:current.sha256});
 message('客户端 4GB 大内存支持（LAA）已'+(saved.enabled?'开启':'关闭')+'，下次启动游戏生效。');
}
async function showSettings(host,mod){
 const sequence=++navigation;
 const data=await request('/api/settings?'+new URLSearchParams({host,mod}));if(sequence!==navigation)return;clear();const n=document.querySelector('.owner-notice');if(n)n.hidden=true;$('page-title').textContent=data.contract.title;
 const current=selectedHost(),entry=[...(current?.mods||[]),...(current?.archive||[])].find(m=>m.id===mod);
 const root=$('content');const back=button(archiveView?'返回内置修复':'返回功能列表',()=>leave()&&showMods(archiveView),'back');back.prepend(icon('back'));root.append(back);
 const meta=element('div',undefined,'mod-meta detail-meta');if(entry){meta.append(chip(entry.enabled?'已启用':'已关闭',entry.enabled?'green':undefined));if(entry.version)meta.append(chip('版本 '+entry.version));}if(developer())meta.append(element('code',mod,'field-help'));root.append(meta);
 root.append(element('p',data.contract.description||'调整此功能的设置。','intro'));
 const required=data.contract.dependencies?.required?.find(rule=>rule.id==='resource_worker');
 if(required)root.append(element('p','当前安装的大地图包需要「64 位资源后台」'+required.minimum+' 或更高版本。','intro'));
 const runtimeLine=element('p',data.runtime?.message||'正在检查游戏／服务器是否已加载此设置…','muted');root.append(runtimeLine,button('刷新生效状态',async()=>{const rows=await request('/api/runtime?'+new URLSearchParams({host}));runtimeLine.textContent=rows[mod]?.message||'未检测到运行中的游戏／服务器';},'ui-btn is-ghost is-small'));
 if(['shop_localization','unit_catalog'].includes(mod)){
  const diagnostic=element('section',undefined,'manager-card');
  const output=element('div');
  diagnostic.append(element('h2','汉化数据检查'),element('p','只读检查当前客户端的汉化词典与机体文本格式是否有误，不会修改任何游戏文件或商品价格。','muted'),button('检查汉化数据',async()=>{
   const result=await request('/api/localization-check?'+new URLSearchParams({host}));
   output.replaceChildren(element('p',result.message,result.status==='blocked'?'error':'muted'),element('p',`${result.records} 条目录记录 · ${result.protected_fields} 个文本字段 · ${result.dictionary.entries} 个词条`,'muted'));
   for(const warning of result.warnings)output.append(element('p',warning,'error'));
   for(const issue of result.issues)output.append(element('p',(issue.scope?'['+issue.scope+'] ':'')+issue.message,'error'));
   if(result.truncated)output.append(element('p','共 '+result.issue_count+' 项问题，显示前32项。修正后请重新检查。','muted'));
  },'ui-btn is-ghost is-small'),output);root.append(diagnostic);
 }
 const userProvider=data.contract.provider_audience==='user';
 if(data.contract.provider&&(ownerTools()||userProvider)){const panel=(state.panels||[]).find(p=>p.id===data.contract.provider);if(panel){const link=button((userProvider?'打开详细配置：':'打开服主管理：')+panel.title,()=>leave()&&showProvider(panel.id),'ui-btn is-ghost is-small');link.prepend(icon(panel.id));root.append(link);}}
 const box=element('section',undefined,'manager-card settings-plate'),fields=element('div',undefined,'settings-grid'),controls={};
 let restart=false;
 for(const field of data.contract.settings){const label=element('label',undefined,'settings-field'),head=element('span',undefined,'field-head'),input=document.createElement(field.type==='choice'?'select':'input');input.dataset.key=field.id;
  // Each field says when a saved change reaches the game.
  const hot=field.activation==='hot_reload';if(!hot)restart=true;
  head.append(element('span',field.label),chip(hot?'即时生效':'重启后生效',hot?'green':'amber'));label.append(head);
  if(field.type==='choice')for(const option of field.options)input.add(new Option(field.option_labels?.[option]||option,option));
  if(field.type!=='choice')input.type=field.type==='boolean'?'checkbox':['integer','number'].includes(field.type)?'number':'text';if(field.type==='boolean')input.className='ui-switch';
  if(field.type==='boolean')input.checked=data.values[field.id];else input.value=data.values[field.id]??'';
  if(field.minimum!==undefined)input.min=field.minimum;if(field.maximum!==undefined)input.max=field.maximum;
  if(field.type==='number')input.step='any';label.append(input);
  if(field.description||field.help){const d=element('small',field.description||field.help,'muted');label.append(d);}
  if(field.audience==='developer')label.classList.add('is-developer-field');
  if(developer())label.append(element('code',field.file+' · '+field.key,'field-help'));fields.append(label);controls[field.id]=input;
 }
 if(data.contract.settings.length){
  box.append(fields);
  const read=field=>{const c=controls[field.id];return field.type==='boolean'?c.checked:['integer','number'].includes(field.type)?Number(c.value):c.value;};
  const write=(field,value)=>{const c=controls[field.id];if(field.type==='boolean')c.checked=value;else c.value=value??'';};
  let saved=Object.fromEntries(data.contract.settings.map(field=>[field.id,read(field)])),justSaved=false;
  const changed=()=>data.contract.settings.filter(field=>read(field)!==saved[field.id]);
  // Nothing on this form is saved until 保存设置: the bar stays in view and says what is pending.
  const bar=element('div',undefined,'savebar'),status=element('span',undefined,'savebar-status');
  const discard=button('放弃修改',()=>{for(const field of data.contract.settings)write(field,saved[field.id]);justSaved=false;refresh();},'ui-btn is-ghost');
  const save=button('保存设置',async()=>{const values=Object.fromEntries(data.contract.settings.map(field=>[field.id,read(field)]));const result=await request('/api/settings',{host,mod,values,revisions:data.revisions});data.revisions=result.revisions;saved=values;justSaved=true;refresh();runtimeLine.textContent=result.runtime?.message||'已保存。';message(runtimeLine.textContent);},'ui-btn is-primary');
  function refresh(){
   const pending=changed().length;bar.classList.toggle('is-dirty',pending>0);bar.classList.toggle('is-saved',!pending&&justSaved);
   status.textContent=pending?'有 '+pending+' 项修改尚未保存':justSaved?(restart?'已保存 · 请重启对应的游戏或服务器使其生效':'已保存 · 游戏运行中会自动加载新设置'):'所有修改已保存（带「重启后生效」的项需重启游戏或服务器）';
   save.disabled=!pending;discard.disabled=!pending;
  }
  box.addEventListener('input',()=>{justSaved=false;refresh();});box.addEventListener('change',()=>{justSaved=false;refresh();});
  guard=()=>{const pending=changed().length;return pending?'「'+data.contract.title+'」有 '+pending+' 项设置尚未保存。':'';};
  bar.append(status,discard,save);refresh();root.append(box,bar);
 }else{box.append(element('p',data.contract.presentation==='automatic_fix'?'这项修复自动工作，不需要设置。':'这个功能没有需要填写的设置，打开开关即可使用。','muted'));root.append(box);}
 if(mod==='native_display')root.append(imagePreview(host,request));
 root.append(supportActions({host,mod}));
}
async function showProvider(id){
 const sequence=++navigation;const config=await request('/api/providers/'+id+'/config');if(sequence!==navigation)return;clear();activePanel=id;renderFrame();$('page-title').textContent=config.title;document.querySelector('.host-tools').hidden=true;
 const root=$('content'),card=element('section',undefined,'manager-card');
 if(!config.embedded_configuration){const details=element('details');details.open=!config.configured;details.append(element('summary',config.configured?'工作目录与配置文件路径（点此修改）':'第一步：设置配置文件与游戏／服务器路径'));
  const grid=element('div',undefined,'settings-grid'),inputs={};for(const [key,title] of Object.entries(config.fields)){if(key==='demo'&&!developer())continue;const label=element('label',title),input=document.createElement('input'),line=element('div',undefined,'path-row');input.value=config.config[key]||'';line.append(input);label.append(line);if(key!=='demo')line.append(button('浏览…',async()=>{const value=await request('/api/pick',{kind:['server_ini','rules','previous','catalog','patterns','lookup','profile','module_binary','symbol_fragment','cover'].includes(key)?'file':'directory'});if(value.path)input.value=value.path;},'quiet'));grid.append(label);inputs[key]=input;}
  details.append(element('p','若某一项是新建配置文件（如 FRP 配置 .json），可直接手填想新建的路径后点「保存位置设置」。','muted'),grid,button('保存位置设置',async()=>{const data=Object.fromEntries(Object.entries(inputs).map(([k,v])=>[k,v.value.trim()]));const saved=await request('/api/providers/'+id+'/config',data);await showProvider(id);if(saved.installation)message(saved.installation.applied?'默认扭蛋已配套安装到客户端和服务端。':'默认扭蛋尚未安装：'+(saved.installation.message||'请检查目标状态后重试'),!saved.installation.applied);},'primary'));card.append(details);root.append(card);}
 if(id==='rewards'&&config.configured){const actions=element('div',undefined,'actions'),installPlan=element('div');for(const [action,title] of [['start','启动钱包服务'],['stop','停止钱包服务']])actions.append(button(title,async()=>{const value=await request('/api/services/rewards.wallet',{action});message(value.error|| (value.running?'钱包服务正在运行':'钱包服务已停止'));}));let installBtn=null;actions.append(button('检查安装 / 更新',async()=>{const value=await request('/api/providers/rewards/api/rewards/install-plan',{});const blocked=value.plan.blockers||[],warnings=value.plan.warnings||[];installPlan.replaceChildren();if(blocked.length)installPlan.append(element('p','需要先处理：'+blocked.join('；'),'error'));if(warnings.length)installPlan.append(element('p','注意事项：'+warnings.join('；'),'muted'));message(blocked.length?'需要先处理：'+blocked.join('；'):'检查通过。请确认选中的对战服务器已关闭。',blocked.length>0);installBtn?.remove();installBtn=null;if(blocked.length)return;installBtn=button('按检查结果安装',async()=>{if(!confirm('按刚才检查的计划安装到选中的服务器？不会停止其他游戏服务。'))return;await request('/api/providers/rewards/api/rewards/install',{review_id:value.review_id});message('安装完成。启动对应服务器后，再查看面板运行状态。');},'primary');card.append(installBtn);}));card.append(actions,installPlan);}
 if(id==='operators'&&config.configured)card.append(button('一键写入上方本机客户端（免手动导包）',async()=>{const current=await request('/api/providers/operators/api/operators');await request('/api/providers/operators/api/operators/update-client',{},'POST',{'X-Catalog-Revision':current.revision});message('副官数据已更新，重新打开这个客户端后生效。');}));
 if(developer()&&config.developer_protocol)root.append(developerProtocol(config.developer_protocol));
 if(!config.configured&&!config.panel_without_configuration){root.append(element('p',config.setup_notice||'先选择已有配置的位置（若首次使用可填写新路径）。这一步不会导入或重置数据库。','intro'),supportActions({provider:id}));return;}
 const mount=element('section',undefined,'provider-root');root.append(mount);
 const timers=new Set(),listeners=[];const ctx={token,hostId,developer:developer(),
  openSettings:(host,mod)=>leave()&&showSettings(host,mod),
  setLighting:async(host,enabled)=>{
    const mod='native_display';
    const client=state.hosts.find(h=>h.id===host);
    if(enabled && !client?.categories?.gameplay)throw Error('请先在游戏功能中启用客户端的游戏功能分类');
    const data=await request('/api/settings?host='+encodeURIComponent(host)+'&mod='+mod);
    const values={lighting:enabled?'cinematic-high':'off'};
    if(enabled&&!data.values.lighting_intensity)values.lighting_intensity=100;
    await request('/api/settings',{host,mod,values,revisions:data.revisions});
    const current=await request('/api/state'), target=current.hosts.find(h=>h.id===host);
    const item=target.mods.find(m=>m.id===mod);
    if(enabled&&!item.enabled)accept(await request('/api/toggle',{host,mod,enabled:true,revision:{global:target.global_revision,manifest:item.revision}}));
    else accept(current);
  },pick:opts=>request('/api/pick',opts),openProvider:id=>leave()&&showProvider(id),request:(path,body,method='POST',headers={})=>request('/api/providers/'+id+path,body,method,headers),fetch:async(path,options={})=>{const headers=new Headers(options.headers);headers.set('X-ModManager-Token',token);return fetch(String(path).startsWith('/api/providers/')?path:'/api/providers/'+id+path,{...options,headers});},setInterval:(fn,ms)=>{const t=setInterval(fn,ms);timers.add(t);return t;},onWindow:(name,fn)=>{window.addEventListener(name,fn);listeners.push([name,fn]);},message,
  // A panel with unsaved edits registers a description of them; leaving the page asks first.
  guard:fn=>{if(sequence===navigation)guard=fn;}};
 message('正在读取…');const module=await import('/panels/'+id+'.js');if(sequence!==navigation)return;const dispose=await module.mount(mount,ctx);if(sequence===navigation){message('');mount.dataset.ready='1';root.append(supportActions({provider:id}));}
 panelCleanup=()=>{timers.forEach(clearInterval);listeners.forEach(([name,fn])=>window.removeEventListener(name,fn));if(dispose)dispose();};
}
// Adding a directory installs the framework in the background; follow it so the cards appear without a reload.
const installing=new Set();
function installed(host){return host.mods.length>0||host.archive.length>0;}
async function addHost(path){
 const before=new Set((state?.hosts||[]).map(h=>h.id));accept(await request('/api/hosts',{path}));
 const added=state.hosts.filter(h=>!before.has(h.id)&&!installed(h)).map(h=>h.id);
 added.forEach(id=>installing.add(id));showMods();if(added.length)followInstall(added);
}
async function followInstall(ids){
 const seq=navigation;let rows=[];
 try{
  for(let i=0;i<150&&ids.length;i++){
   await new Promise(resolve=>setTimeout(resolve,2000));
   let next,updates;try{[next,updates]=await Promise.all([request('/api/state'),request('/api/updates')]);}catch{continue;}
   rows=(updates.hosts||[]).filter(r=>ids.includes(r.id)&&['error','waiting'].includes(r.status));
   ids=ids.filter(id=>{const host=next.hosts.find(h=>h.id===id);return host&&!installed(host)&&!rows.some(r=>r.id===id);});
   if(!ids.length){
    installing.clear();
    if(activePanel===null&&navigation===seq&&!document.querySelector('dialog[open]')){accept(next);showMods(archiveView);}else state=next;
    if(rows.length)message(rows[0].message||'部分目录暂未安装，查看左下角「更新」',rows.some(r=>r.status==='error'));
    else message('框架已装好，下面列出可管理的功能。');
    return;
   }
  }
 }finally{installing.clear();}
}
async function openPath(){try{const value=await request('/api/pick',{kind:'directory'});if(!value.path)return;await addHost(value.path);}catch(error){message(error.message,true);$('path-title').textContent='添加游戏客户端或服务器目录';$('host-path').value='';$('path-dialog').showModal();}}
async function showServices(){
 ++navigation;activePanel='services';clear();renderFrame();$('page-title').textContent='后台任务';document.querySelector('.host-tools').hidden=true;
 const data=await request('/api/services'),root=$('content');
 root.append(element('p','服主功能的后台服务由 Manager 统一启动和停止。退出 Manager 后服务会停止，下次打开时自动恢复已启用的任务。','intro'));
 if(!data.services.length&&!data.resources.length)root.append(element('section','目前没有后台任务。','empty-state'));
 for(const item of data.services){
  const card=element('section',undefined,'manager-card'),title=element('h2',item.title,'service-title');title.prepend(led(item.running?(item.healthy===false?'warn':'on'):(item.error?'error':'off')));
  card.append(title,element('p',(item.running?(item.healthy===false?'正在启动，等待服务就绪…':'正在运行'):'已停止')+(item.desired?' · 打开 Manager 时自动恢复':''),'muted'));
  if(item.error)card.append(element('p',item.error,'error'));
  card.append(button(item.desired?'停止任务':'启动任务',async()=>{await request('/api/services/'+item.id,{action:item.desired?'stop':'start'});await showServices();},'primary'));
  if(developer())card.append(element('code',item.id+' · owner='+item.owner,'field-help'));
  root.append(card);
 }
 if(developer())for(const item of data.resources){const card=element('section',undefined,'manager-card');card.append(element('h2',item.id==='shop.bridge'?'商城业务通道':'内部业务通道'),element('p',item.running?'按需运行，由 Manager 管理':'已停止','muted'));root.append(card);}
}
$('nav-services').onclick=()=>leave()&&showServices().catch(e=>message(e.message,true));
async function showUpdates(){
 const sequence=++navigation;activePanel='updates';clear();renderFrame();$('page-title').textContent='更新';document.querySelector('.host-tools').hidden=true;
 const root=$('content'),card=element('section',undefined,'manager-card');root.append(card);
 let pending=false,lastUpdateSnapshot='';
 const refresh=async()=>{if(pending||sequence!==navigation||!card.isConnected)return;pending=true;try{
  const u=await request('/api/updates');if(sequence!==navigation||!card.isConnected)return;
  const snapshot=JSON.stringify(u);if(snapshot===lastUpdateSnapshot)return;lastUpdateSnapshot=snapshot;
  if(u.program_managed_by_client){card.replaceChildren(element('h2','管理器版本'),element('p','当前版本 '+u.current_version+'；程序与运行文件统一跟随上方服主联机配置更新。','muted'));return;}card.replaceChildren(element('h2','管理器与官方模组框架更新'),element('p','正式版 (Stable) 提供稳定功能；测试版 (Beta) 包含最新测试功能。设为「服主 DIY」或「联机玩家」的目录只更新管理器本身，不会自动覆盖游戏 Mod。','intro'));
  const channels=element('div',undefined,'actions');
  for(const [id,label] of (u.git_source?[]:[['stable','正式版 Stable（推荐）'],['beta','测试版 Beta（含开发中的新功能）']])){const b=button(label,async()=>{await request('/api/updates',{action:'channel',channel:id});await refresh();},u.channel===id?'ui-btn is-primary':'ui-btn is-ghost');b.setAttribute('aria-pressed',String(u.channel===id));channels.append(b);}
  const auto=element('input');auto.type='checkbox';auto.className='ui-switch';auto.checked=u.automatic;auto.onchange=async()=>{try{await request('/api/updates',{action:'automatic',enabled:auto.checked});}catch(e){auto.checked=!auto.checked;message(e.message,true);}};
  const autoLabel=element('label',undefined,'update-auto');autoLabel.append(auto,document.createTextNode('自动检查并安装更新'));if(u.git_source)channels.append(element('p','当前使用自定义 Git 框架源（通道：'+u.git_source.channel+'）；切换正式版／测试版时请同步核对镜像分支。','muted'));card.append(channels,autoLabel);
  card.append(element('p','管理器 '+u.current_version+(u.latest_version&&u.phase!=='current'&&u.latest_version!==u.current_version?' · 可用版本 '+u.latest_version:''),'muted'),element('p',u.message,'update-status'));
  if(u.error)card.append(element('p',u.error,'error'));
  const actions=element('div',undefined,'actions');actions.append(button('检查更新',async()=>{await request('/api/updates',{action:'check'});},'ui-btn is-blue'));
  if(u.latest_version&&u.phase!=='current')actions.append(button('立即更新',async()=>{await request('/api/updates',{action:'install'});},'ui-btn is-primary'));
  if(u.manager_restart)actions.append(button('重启管理器完成更新',async()=>{await request('/api/updates',{action:'restart'});message('管理器正在重启，新页面会自动打开。');},'ui-btn is-primary'));
  card.append(actions);
  for(const h of u.hosts||[])card.append(element('p',h.name+' · '+({installed:'已更新',waiting:'等待关闭',newer:'已安装较新版本',owner:'服主 DIY（不自动覆盖）',player:'跟随服主更新',client_runtime:'跟随服主联机配置',error:'暂未更新'}[h.status]||h.status)+(h.message?'：'+h.message:''),h.status==='error'?'error':'muted'));
  if(u.notes){const details=element('details');details.append(element('summary','版本说明'),element('pre',u.notes,'release-notes'));card.append(details);}
  card.append(element('p','更新会保留已有的 Mod 开关、自定义参数、机体资源与本地数据。测试版 (Beta) 仍不会安装仅限调试的诊断工具。','muted'));enhance();
 }finally{pending=false;}};
 const safety=element('section',undefined,'manager-card');root.append(safety);
 const safetyRefresh=async()=>{if(sequence!==navigation||!safety.isConnected)return;const data=await request('/api/safety');if(sequence!==navigation||!safety.isConnected)return;safety.hidden=!ownerTools()&&!data.changes.length;safety.replaceChildren(element('h2','服务端数据变更生效状态'),element('p','修改机体、扭蛋、副官、贴纸等服务端数据后，需重启对应服务端程序才会生效；这里显示各服务是否已完成重启加载。','muted'));
  if(!data.changes.length)safety.append(element('p','目前没有待重启生效的服务端数据变更。','muted'));
  const labels={working:'处理中',pending_restart:'待重启服务端',active:'已生效',recovery_required:'需核对备份',failed:'未完成',superseded:'已由后续变更替代'};
  for(const row of data.changes){safety.append(element('h3',row.title+' · '+(labels[row.status]||'待核对')),element('p',row.message||'请确认对应服务端已重启','muted'));for(const node of row.nodes)safety.append(element('p',node.node+'：'+node.reason,node.ready?'muted':'error'));}};
 await refresh();if(sequence!==navigation||!card.isConnected)return;await safetyRefresh();if(sequence!==navigation||!card.isConnected)return;const {mountOwnerUpdates}=await import('/owner_updates.js');if(sequence!==navigation||!card.isConnected)return;const stopOwner=await mountOwnerUpdates({root,request,element,button,message,hostId,owner:ownerTools()});if(sequence!==navigation||!card.isConnected){stopOwner();return;}
 const timeCard=element('section',undefined,'manager-card'),timeDetails=element('details'),zone=element('input');zone.type='number';zone.min='-720';zone.max='840';
 zone.value=state.timezone?.configured_offset_minutes??'';zone.placeholder='留空自动跟随系统';
 const timeLabel=element('label','固定时区偏移（分钟，例如北京时间 UTC+8 填 480；留空自动跟随系统）');timeLabel.append(zone);
 timeDetails.append(element('summary','界面时区设置（默认跟随系统时间，一般无需修改）'),element('p','默认跟随本机或服务器系统时间。只有在同一台机器需要固定其他时区时才需填写。','muted'),timeLabel,
  button('保存时区设置',async()=>{accept(await request('/api/timezone',{utc_offset_minutes:zone.value.trim()===''?null:Number(zone.value)}));message('时区设置已保存，重新打开相关页面后生效。');},'ui-btn is-primary'));
 timeCard.append(timeDetails);root.append(timeCard);
 const timer=setInterval(()=>{if(sequence!==navigation||!card.isConnected){clearInterval(timer);stopOwner();return;}Promise.all([refresh(),safetyRefresh()]).catch(e=>message(e.message,true));},3000);panelCleanup=()=>{clearInterval(timer);stopOwner();};
}
$('nav-updates').onclick=()=>leave()&&showUpdates().catch(e=>message(e.message,true));
$('create-entrypoints').onclick=async()=>{try{const result=await request('/api/entrypoints',{});if(result.created===0&&result.kept===0)message('请先点击右上角「添加目录」加入游戏客户端，再生成快捷方式。');else message(`已在客户端目录生成 ${result.created} 个「0_更新与管理」快捷方式，保留 ${result.kept} 个已有快捷方式。`);}catch(e){message(e.message,true);}};
$('nav-mods').onclick=()=>leave()&&showMods(false);$('nav-archive').onclick=()=>leave()&&showMods(true);
$('host-select').onchange=()=>{if(!leave()){$('host-select').value=hostId;return;}hostId=$('host-select').value;showMods(archiveView);};$('add-host').onclick=()=>leave()&&openPath();
$('owner-show').onclick=()=>{localStorage.setItem(OWNER_KEY,'1');renderFrame();};
 $('owner-hide').onclick=()=>{if(activePanel!==null&&!leave())return;localStorage.removeItem(OWNER_KEY);if(activePanel!==null){showMods(false);}else renderFrame();};
$('confirm-host').onclick=async event=>{event.preventDefault();try{const path=$('host-path').value.trim();$('path-dialog').close();await addHost(path);}catch(e){message(e.message,true);$('path-dialog').showModal();}};
$('change-mode').onclick=async()=>{if(!leave())return;try{accept(await request('/api/mode',{mode:state.mode==='standard'?'developer':'standard'}));if(activePanel==='updates')await showUpdates();else if(activePanel==='services'&&ownerTools())await showServices();else if(activePanel&&activePanel!=='services'&&ownerTools())await showProvider(activePanel);else showMods(archiveView);}catch(e){message(e.message,true);}};
$('exit-manager').onclick=async()=>{const pending=guard?guard():'';if(!confirm((pending?pending+'\n\n离开将丢失未保存的修改。\n\n':'')+'确定退出管理器吗？（正在运行的游戏或服务器不会关闭。）'))return;try{await request('/api/exit',{});$('content').replaceChildren(element('section','管理器已退出，可以关闭本页。','empty-state'));}catch(e){message(e.message,true);}};
try{const initial=await request('/api/state');token=initial.session_token;accept(initial);if(!ownerTools()&&state.hosts.some(h=>h.complete_runtime))await showUpdates();else showMods();}catch(e){message(e.message,true);}
